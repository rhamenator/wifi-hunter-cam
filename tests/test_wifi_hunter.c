#include "wifi_hunter/bands.h"
#include "wifi_hunter/camera.h"
#include "wifi_hunter/csi.h"
#include "wifi_hunter/detector.h"
#include "wifi_hunter/image_io.h"
#include "wifi_hunter/protocol.h"
#include "wifi_hunter/rf_sources.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg);  \
            g_failures++;                                                    \
        }                                                                    \
    } while (0)

static void test_bands_and_interband_gaps(void) {
    CHECK(wh_is_non_wifi_interband(433.92), "433.92 MHz must be inter-band non-Wi-Fi");
    CHECK(wh_is_non_wifi_interband(915.0), "915 MHz ISM must be inter-band non-Wi-Fi");
    CHECK(wh_is_non_wifi_interband(1280.0), "1.28 GHz analog cam must be inter-band non-Wi-Fi");
    CHECK(wh_is_non_wifi_interband(1575.42), "GPS L1 must be inter-band non-Wi-Fi");
    CHECK(wh_is_non_wifi_interband(1900.0), "1.9 GHz DECT/Cell must be inter-band non-Wi-Fi");
    CHECK(!wh_is_non_wifi_interband(2437.0), "2.4 GHz Wi-Fi ch 6 must be Wi-Fi");
    CHECK(wh_is_non_wifi_interband(3550.0), "3.55 GHz CBRS/mid-gap must be inter-band non-Wi-Fi");
    CHECK(!wh_is_non_wifi_interband(5180.0), "5 GHz Wi-Fi ch 36 must be Wi-Fi");
    CHECK(wh_is_non_wifi_interband(5865.0), "5.865 GHz FPV video must be inter-band non-Wi-Fi");

    double lam_24 = wh_wavelength_cm(2450.0);
    CHECK(lam_24 > 12.0 && lam_24 < 12.5, "2.45 GHz wavelength should be ~12.2 cm");
    double lam_58 = wh_wavelength_cm(5800.0);
    CHECK(lam_58 > 5.0 && lam_58 < 5.3, "5.8 GHz wavelength should be ~5.17 cm");

    CHECK(fabs(wh_wifi_channel_to_mhz(6) - 2437.0) < 0.01, "Channel 6 = 2437 MHz");
    CHECK(fabs(wh_wifi_channel_to_mhz(149) - 5745.0) < 0.01, "Channel 149 = 5745 MHz");
}

static void test_esp32_wire_roundtrip_and_csi(void) {
    wh_rf_simulator_t sim;
    wh_sim_init_default_room(&sim);

    wh_wifi_obs_t tx_obs;
    wh_sim_generate_csi_packet(&sim, &sim.emitters[0], 0.0f, &tx_obs);
    tx_obs.node_id = 3;
    tx_obs.timestamp_us = 123456789ULL;

    uint8_t wire[512];
    size_t wire_len = wh_encode_esp32_packet(&tx_obs, wire, sizeof(wire));
    CHECK(wire_len > 67u, "Wire packet must encode header + CSI");

    wh_wifi_obs_t rx_obs;
    CHECK(wh_decode_esp32_packet(wire, wire_len, &rx_obs), "Wire decode must succeed");
    CHECK(rx_obs.node_id == 3, "Node ID preserved");
    CHECK(rx_obs.channel == tx_obs.channel, "Channel preserved");
    CHECK(rx_obs.rssi_dbm == tx_obs.rssi_dbm, "RSSI preserved");
    CHECK(rx_obs.timestamp_us == 123456789ULL, "Timestamp preserved");
    CHECK(memcmp(rx_obs.src_mac, tx_obs.src_mac, 6) == 0, "MAC preserved");
    CHECK(strcmp(rx_obs.ssid, "HomeNet-Main") == 0, "SSID preserved");
    CHECK(rx_obs.csi_len == tx_obs.csi_len, "CSI length preserved");

    /* Verify CSI motion tracker detects sudden disturbance */
    wh_csi_tracker_t trk;
    wh_csi_tracker_init(&trk);
    wh_csi_features_t f_still, f_move;
    wh_csi_extract(rx_obs.csi_iq, rx_obs.csi_len, &f_still);
    CHECK(f_still.count == 52, "52 OFDM subcarriers extracted");
    CHECK(f_still.mean_amp > 20.0f, "CSI amplitude non-trivial");

    wh_csi_tracker_update(&trk, &f_still);
    float calm_score = wh_csi_tracker_update(&trk, &f_still);
    CHECK(calm_score < 0.02f, "Static CSI should produce near-zero motion score");

    wh_wifi_obs_t move_obs;
    wh_sim_generate_csi_packet(&sim, &sim.emitters[0], 1.0f, &move_obs);
    wh_csi_extract(move_obs.csi_iq, move_obs.csi_len, &f_move);
    float move_score = wh_csi_tracker_update(&trk, &f_move);
    CHECK(move_score > 0.25f, "Disturbed CSI must trigger high motion score");
}

static void test_rogue_detector_wifi_and_interband(void) {
    wh_detector_t det;
    wh_detector_init(&det);

    uint8_t legit_mac[6];
    CHECK(wh_parse_mac("AA:BB:CC:10:20:30", legit_mac), "Parse legit MAC");
    wh_detector_allow_mac(&det, legit_mac, "HomeNet-Main", 6);

    /* 1. Evil Twin: same SSID, unknown MAC */
    wh_wifi_obs_t evil;
    CHECK(wh_parse_monitor_csv_line("DE:AD:BE:EF:05:09,DE:AD:BE:EF:05:09,149,-38,0,8,HomeNet-Main", &evil),
          "Parse monitor CSV");
    wh_rogue_alert_t alert;
    CHECK(wh_detector_ingest_wifi(&det, &evil, &alert), "Evil Twin must alert");
    CHECK(alert.type == WH_ALERT_EVIL_TWIN, "Alert type must be EVIL_TWIN");

    /* 2. Multi-node strongest RSSI localization */
    evil.node_id = 1; evil.rssi_dbm = -72;
    wh_detector_ingest_wifi(&det, &evil, NULL);
    evil.node_id = 2; evil.rssi_dbm = -41;
    wh_detector_ingest_wifi(&det, &evil, NULL);
    evil.node_id = 3; evil.rssi_dbm = -65;
    wh_detector_ingest_wifi(&det, &evil, NULL);
    int8_t best_rssi = -127;
    uint8_t best_node = wh_detector_strongest_node(&det, evil.src_mac, &best_rssi);
    CHECK(best_node == 2 && best_rssi == -41, "Node 2 must win strongest-node localization");

    /* 3. Hidden SSID from unknown MAC */
    wh_wifi_obs_t hidden;
    CHECK(wh_parse_monitor_csv_line("DE:AD:BE:EF:01:02,DE:AD:BE:EF:01:02,11,-40,0,8,<hidden>", &hidden),
          "Parse hidden SSID monitor CSV");
    CHECK(wh_detector_ingest_wifi(&det, &hidden, &alert), "Hidden SSID must alert");
    CHECK(alert.type == WH_ALERT_HIDDEN_SSID, "Alert type must be HIDDEN_SSID");

    /* 4. Wideband inter-band RF spike detection (hackrf_sweep + TinySA) */
    wh_detector_set_learning(&det, true);
    wh_spectrum_bin_t bins[16];
    size_t n = wh_parse_hackrf_sweep_line(
        "2026-12-13, 06:15:00.000000, 1278000000, 1283000000, 1000000, 20, -94.0, -93.5, -94.2, -93.8, -94.1",
        bins, 16);
    CHECK(n == 5, "hackrf_sweep line must yield 5 bins");
    for (size_t i = 0; i < n; ++i) {
        wh_detector_ingest_spectrum_bin(&det, &bins[i], NULL);
    }
    wh_detector_set_learning(&det, false);

    /* Inject 1.28 GHz covert analog camera spike via TinySA format */
    wh_spectrum_bin_t spike;
    CHECK(wh_parse_tinysa_line("1280500000 -42.5", &spike), "Parse TinySA Hz line");
    CHECK(wh_detector_ingest_spectrum_bin(&det, &spike, &alert), "1.28 GHz spike must alert");
    CHECK(alert.type == WH_ALERT_INTERBAND_RF_SPIKE, "Alert must be INTERBAND_RF_SPIKE");
    CHECK(strcmp(alert.band_name, "VID-1.2G") == 0, "Band name must be VID-1.2G");
}

static void test_camera_projection_calibration_and_png(void) {
    wh_camera_config_t cfg;
    wh_camera_config_default(&cfg, 960, 540);

    int u = 0, v = 0;
    CHECK(wh_camera_project(&cfg, 0.0, 0.0, &u, &v), "Center projects inside image");
    CHECK(abs(u - 480) <= 1 && abs(v - 270) <= 1, "Center maps to (480, 270)");

    double az = 0.0, el = 0.0;
    CHECK(wh_camera_unproject(&cfg, u, v, &az, &el), "Unproject succeeds");
    CHECK(fabs(az) < 0.2 && fabs(el) < 0.2, "Roundtrip projection matches");

    /* Boresight calibration: antenna reads +6.5 deg right, -2.0 deg down for true (0,0) target */
    wh_camera_calibrate_boresight(&cfg, 0.0, 0.0, 6.5, -2.0);
    CHECK(wh_camera_project(&cfg, 6.5, -2.0, &u, &v), "Calibrated boresight projects to center");
    CHECK(abs(u - 480) <= 1 && abs(v - 270) <= 1, "Calibrated offset centers RF peak");

    /* End-to-end simulator scan + deconvolution + hotspot finder + PNG output */
    wh_camera_config_default(&cfg, 320, 180);
    wh_rf_simulator_t sim;
    wh_sim_init_default_room(&sim);

    wh_rf_grid_t grid;
    wh_rf_grid_init(&grid, 36, 24, cfg.hfov_deg, cfg.vfov_deg, sim.noise_floor_dbm);
    uint8_t target_mac[6];
    wh_parse_mac("DE:AD:BE:EF:01:02", target_mac);

    for (size_t gy = 0; gy < grid.grid_h; ++gy) {
        for (size_t gx = 0; gx < grid.grid_w; ++gx) {
            double caz = 0.0, cel = 0.0;
            wh_rf_grid_cell_angle(&grid, gx, gy, &caz, &cel);
            float p = wh_sim_sample_direction_dbm(&sim, caz, cel, 2400.0, 2500.0, true, target_mac);
            wh_rf_grid_stamp(&grid, caz, cel, p);
        }
    }

    wh_rf_grid_deconvolve(&grid, 1.5f, 4);
    wh_hotspot_t spots[4];
    size_t n_spots = wh_rf_grid_find_hotspots(&grid, &cfg, 12.0f, spots, 4);
    CHECK(n_spots >= 1, "Must find at least primary hidden camera hotspot");
    CHECK(fabs(spots[0].az_deg - (-18.0)) < 6.0 && fabs(spots[0].el_deg - 12.0) < 6.0,
          "Primary hotspot must localize hidden Wi-Fi cam near (-18, +12) deg");

    /* Verify PNG writer creates valid PNG signature */
    uint8_t *rgb = (uint8_t *)calloc(320u * 180u * 3u, 1u);
    CHECK(rgb != NULL, "Alloc test RGB buffer");
    if (rgb != NULL) {
        wh_render_demo_optical_room(rgb, 320, 180, &cfg);
        wh_camera_composite_overlay(&cfg, &grid, rgb, 10.0f, 0.7f);
        const char *tmp_png = "test_rf_overlay.png";
        CHECK(wh_write_png_rgb(tmp_png, rgb, 320, 180), "Write pure-C PNG");
        FILE *fp = fopen(tmp_png, "rb");
        CHECK(fp != NULL, "Re-open written PNG");
        if (fp != NULL) {
            uint8_t sig[8] = {0};
            size_t r = fread(sig, 1, 8, fp);
            fclose(fp);
            remove(tmp_png);
            CHECK(r == 8 && sig[0] == 137 && sig[1] == 'P' && sig[2] == 'N' && sig[3] == 'G',
                  "PNG file header signature valid");
        }
        free(rgb);
    }
}

int main(void) {
    test_bands_and_interband_gaps();
    test_esp32_wire_roundtrip_and_csi();
    test_rogue_detector_wifi_and_interband();
    test_camera_projection_calibration_and_png();

    if (g_failures == 0) {
        printf("ALL TESTS PASSED\n");
        return 0;
    }
    fprintf(stderr, "%d TEST(S) FAILED\n", g_failures);
    return 1;
}
