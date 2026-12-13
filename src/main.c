#include "wifi_hunter/bands.h"
#include "wifi_hunter/camera.h"
#include "wifi_hunter/csi.h"
#include "wifi_hunter/detector.h"
#include "wifi_hunter/image_io.h"
#include "wifi_hunter/protocol.h"
#include "wifi_hunter/rf_sources.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(void) {
    printf(
        "wifi-hunter (C11) — Wi-Fi CSI + Wideband Inter-Band Optical-RF Camera Engine\n"
        "Usage:\n"
        "  wifi-hunter bands\n"
        "  wifi-hunter demo-scan [out_dir]\n"
        "  wifi-hunter sentinel-udp [port]\n"
        "  wifi-hunter parse-hackrf <csv_file|-> [baseline_sweeps]\n"
        "  wifi-hunter parse-tinysa <sweep_file|-> [baseline_sweeps]\n"
        "  wifi-hunter calibrate <known_az> <known_el> <measured_az> <measured_el>\n"
    );
}

static int cmd_bands(void) {
    size_t n = 0;
    const wh_band_info_t *bands = wh_get_band_table(&n);
    printf("%-12s | %-15s | %-7s | %-9s | %-9s | %s\n",
           "SHORT", "RANGE (MHz)", "TYPE", "LAMBDA", "LPDA BW", "TYPICAL ROGUE SOURCES");
    printf("-------------+-----------------+---------+-----------+-----------+--------------------------------------\n");
    for (size_t i = 0; i < n; ++i) {
        double mid = 0.5 * (bands[i].start_mhz + bands[i].end_mhz);
        printf("%-12s | %6.0f - %6.0f | %-7s | %6.1f cm | %6.1f dg | %s\n",
               bands[i].short_name,
               bands[i].start_mhz,
               bands[i].end_mhz,
               bands[i].is_wifi ? "Wi-Fi" : "InterRF",
               wh_wavelength_cm(mid),
               wh_approx_beamwidth_deg(mid, 22.0),
               bands[i].typical_rogue_sources);
    }
    return 0;
}

static bool render_sim_pass(wh_rf_simulator_t *sim, const wh_camera_config_t *cfg,
                            double min_mhz, double max_mhz,
                            bool rogue_only, const uint8_t *filter_mac,
                            bool deconvolve, const char *title, const char *out_path) {
    wh_rf_grid_t grid;
    wh_rf_grid_init(&grid, 36, 24, cfg->hfov_deg, cfg->vfov_deg, sim->noise_floor_dbm);

    for (size_t gy = 0; gy < grid.grid_h; ++gy) {
        for (size_t gx = 0; gx < grid.grid_w; ++gx) {
            double az = 0.0, el = 0.0;
            wh_rf_grid_cell_angle(&grid, gx, gy, &az, &el);
            float p = wh_sim_sample_direction_dbm(sim, az, el, min_mhz, max_mhz,
                                                  rogue_only, filter_mac);
            wh_rf_grid_stamp(&grid, az, el, p);
        }
    }

    if (deconvolve) {
        wh_rf_grid_deconvolve(&grid, 1.8f, 6);
    }

    size_t img_bytes = (size_t)cfg->image_width * (size_t)cfg->image_height * 3u;
    uint8_t *rgb = (uint8_t *)malloc(img_bytes);
    if (rgb == NULL) return false;

    wh_render_demo_optical_room(rgb, cfg->image_width, cfg->image_height, cfg);
    wh_camera_composite_overlay(cfg, &grid, rgb, 10.0f, 0.72f);

    wh_hotspot_t spots[WH_MAX_HOTSPOTS];
    size_t n_spots = wh_rf_grid_find_hotspots(&grid, cfg, 16.0f, spots, WH_MAX_HOTSPOTS);

    for (size_t i = 0; i < n_spots; ++i) {
        wh_draw_crosshair(rgb, cfg->image_width, cfg->image_height,
                          spots[i].pixel_u, spots[i].pixel_v, 14, 0, 255, 210);
        char tag[64];
        snprintf(tag, sizeof(tag), "#%u %.0fDBM (%+.0f,%+.0f)",
                 (unsigned)(i + 1), spots[i].power_dbm, spots[i].az_deg, spots[i].el_deg);
        int tx = spots[i].pixel_u + 16;
        if (tx + 140 > cfg->image_width) tx = spots[i].pixel_u - 150;
        wh_draw_rect_filled(rgb, cfg->image_width, cfg->image_height,
                            tx - 3, spots[i].pixel_v - 10, 142, 13, 12, 16, 22, 0.78f);
        wh_draw_text(rgb, cfg->image_width, cfg->image_height,
                     tx, spots[i].pixel_v - 7, 1, 255, 255, 255, tag);
    }

    /* Top HUD banner */
    wh_draw_rect_filled(rgb, cfg->image_width, cfg->image_height, 0, 0, cfg->image_width, 32,
                        10, 14, 20, 0.82f);
    wh_draw_text(rgb, cfg->image_width, cfg->image_height, 14, 10, 2, 0, 240, 200, title);

    /* Bottom status HUD */
    char footer[128];
    snprintf(footer, sizeof(footer),
             "BAND: %.0f-%.0f MHZ | PEAK: %.1f DBM | HOTSPOTS: %u | DECONV: %s",
             min_mhz, max_mhz, grid.peak_dbm, (unsigned)n_spots, deconvolve ? "ON" : "OFF");
    wh_draw_rect_filled(rgb, cfg->image_width, cfg->image_height,
                        0, cfg->image_height - 26, cfg->image_width, 26, 10, 14, 20, 0.82f);
    wh_draw_text(rgb, cfg->image_width, cfg->image_height,
                 14, cfg->image_height - 17, 1, 220, 235, 245, footer);

    bool ok = wh_write_png_rgb(out_path, rgb, cfg->image_width, cfg->image_height);
    free(rgb);

    printf("Rendered %-46s -> %u hotspots (peak %.1f dBm)\n",
           out_path, (unsigned)n_spots, grid.peak_dbm);
    for (size_t i = 0; i < n_spots; ++i) {
        printf("   Hotspot #%u: az=%+5.1f deg, el=%+5.1f deg, %.1f dBm (Geiger %.0f Hz)\n",
               (unsigned)(i + 1), spots[i].az_deg, spots[i].el_deg, spots[i].power_dbm,
               wh_geiger_freq_hz(spots[i].power_dbm, sim->noise_floor_dbm));
    }
    return ok;
}

static int cmd_demo_scan(const char *out_dir) {
    wh_rf_simulator_t sim;
    wh_sim_init_default_room(&sim);

    /* Run Sentinel Rogue Detector over simulated room first */
    wh_detector_t det;
    wh_detector_init(&det);
    uint8_t legit_mac[6];
    wh_parse_mac("AA:BB:CC:10:20:30", legit_mac);
    wh_detector_allow_mac(&det, legit_mac, "HomeNet-Main", 6);

    /* Seed ambient wideband floor at -94 dBm */
    wh_detector_set_learning(&det, true);
    for (double f = 300.0; f <= 6000.0; f += 1.0) {
        wh_spectrum_bin_t b = {f, -94.0f, 0};
        wh_detector_ingest_spectrum_bin(&det, &b, NULL);
    }
    wh_detector_set_learning(&det, false);

    printf("=== Sentinel Rogue Scan Summary (Wi-Fi + Inter-Band Non-Wi-Fi) ===\n");
    for (size_t i = 0; i < sim.emitter_count; ++i) {
        const wh_sim_emitter_t *em = &sim.emitters[i];
        if (em->is_ghost_mirror) continue;
        wh_rogue_alert_t alert;
        if (em->is_wifi) {
            wh_wifi_obs_t obs;
            wh_sim_generate_csi_packet(&sim, em, 0.05f, &obs);
            if (wh_detector_ingest_wifi(&det, &obs, &alert)) {
                printf("  [ALERT %-14s] %s\n", wh_alert_type_name(alert.type), alert.detail);
            }
        } else {
            wh_spectrum_bin_t bin = {em->freq_mhz, em->tx_power_dbm, 0};
            if (wh_detector_ingest_spectrum_bin(&det, &bin, &alert)) {
                printf("  [ALERT %-14s] %s\n", wh_alert_type_name(alert.type), alert.detail);
            }
        }
    }

    wh_camera_config_t cfg;
    wh_camera_config_default(&cfg, 960, 540);

    char p1[512], p2[512], p3[512], p4[512];
    snprintf(p1, sizeof(p1), "%s/01_all_rf_300_6000mhz.png", out_dir);
    snprintf(p2, sizeof(p2), "%s/02_rogue_wifi_2g4_5g.png", out_dir);
    snprintf(p3, sizeof(p3), "%s/03_interband_non_wifi.png", out_dir);
    snprintf(p4, sizeof(p4), "%s/04_target_mac_deconvolved.png", out_dir);

    uint8_t hidden_cam_mac[6];
    wh_parse_mac("DE:AD:BE:EF:01:02", hidden_cam_mac);

    printf("\n=== Rendering Optical + RF Camera Composites ===\n");
    bool ok = true;
    ok &= render_sim_pass(&sim, &cfg, 300.0, 6000.0, false, NULL, false,
                          "RF CAM | ALL SIGNALS (300-6000 MHZ)", p1);
    ok &= render_sim_pass(&sim, &cfg, 2400.0, 5850.0, true, NULL, true,
                          "RF CAM | ROGUE WIFI ONLY (2.4 + 5 GHZ)", p2);
    ok &= render_sim_pass(&sim, &cfg, 300.0, 2399.0, true, NULL, true,
                          "RF CAM | INTER-BAND NON-WIFI (300-2399 MHZ)", p3);
    ok &= render_sim_pass(&sim, &cfg, 2400.0, 2500.0, true, hidden_cam_mac, true,
                          "RF CAM | MAC LOCK DE:AD:BE:EF:01:02 (DECONV)", p4);

    return ok ? 0 : 1;
}

static int cmd_sentinel_udp(uint16_t port) {
    wh_udp_receiver_t rx;
    if (!wh_udp_receiver_open(&rx, port)) {
        fprintf(stderr, "Failed to open UDP port %u\n", (unsigned)port);
        return 1;
    }
    wh_detector_t det;
    wh_detector_init(&det);
    printf("Listening for ESP32-S3 CSI + Rogue packets on UDP :%u (Ctrl+C to stop)...\n",
           (unsigned)port);

    for (;;) {
        wh_wifi_obs_t obs;
        int rc = wh_udp_receiver_poll(&rx, &obs, 500);
        if (rc > 0) {
            wh_rogue_alert_t alert;
            if (wh_detector_ingest_wifi(&det, &obs, &alert)) {
                printf("[%s] %s (strongest node=%u)\n",
                       wh_alert_type_name(alert.type), alert.detail,
                       (unsigned)alert.strongest_node_id);
            }
        }
    }
}

static int cmd_parse_wideband(const char *path, bool is_hackrf, int baseline_lines) {
    FILE *fp = (strcmp(path, "-") == 0) ? stdin : fopen(path, "r");
    if (fp == NULL) {
        fprintf(stderr, "Cannot open %s\n", path);
        return 1;
    }

    wh_detector_t det;
    wh_detector_init(&det);
    wh_detector_set_learning(&det, true);

    char line[4096];
    int line_no = 0;
    size_t alerts = 0;
    wh_spectrum_bin_t bins[128];

    while (fgets(line, sizeof(line), fp) != NULL) {
        line_no++;
        if (line_no == baseline_lines + 1) {
            wh_detector_set_learning(&det, false);
            printf("Baseline locked after %d lines; hunting inter-band spikes...\n", baseline_lines);
        }

        if (is_hackrf) {
            size_t n = wh_parse_hackrf_sweep_line(line, bins, 128);
            for (size_t i = 0; i < n; ++i) {
                wh_rogue_alert_t alert;
                if (wh_detector_ingest_spectrum_bin(&det, &bins[i], &alert)) {
                    printf("[%s] %s\n", alert.band_name, alert.detail);
                    alerts++;
                }
            }
        } else {
            wh_spectrum_bin_t bin;
            if (wh_parse_tinysa_line(line, &bin)) {
                wh_rogue_alert_t alert;
                if (wh_detector_ingest_spectrum_bin(&det, &bin, &alert)) {
                    printf("[%s] %s\n", alert.band_name, alert.detail);
                    alerts++;
                }
            }
        }
    }

    if (fp != stdin) fclose(fp);
    printf("Processed %d lines, raised %u RF spike alerts.\n", line_no, (unsigned)alerts);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        print_usage();
        return 0;
    }

    if (strcmp(argv[1], "bands") == 0) {
        return cmd_bands();
    }
    if (strcmp(argv[1], "demo-scan") == 0) {
        const char *dir = (argc >= 3) ? argv[2] : ".";
        return cmd_demo_scan(dir);
    }
    if (strcmp(argv[1], "sentinel-udp") == 0) {
        uint16_t port = (argc >= 3) ? (uint16_t)atoi(argv[2]) : 5510u;
        return cmd_sentinel_udp(port);
    }
    if (strcmp(argv[1], "parse-hackrf") == 0 && argc >= 3) {
        int base = (argc >= 4) ? atoi(argv[3]) : 50;
        return cmd_parse_wideband(argv[2], true, base);
    }
    if (strcmp(argv[1], "parse-tinysa") == 0 && argc >= 3) {
        int base = (argc >= 4) ? atoi(argv[3]) : 50;
        return cmd_parse_wideband(argv[2], false, base);
    }
    if (strcmp(argv[1], "calibrate") == 0 && argc >= 6) {
        wh_camera_config_t cfg;
        wh_camera_config_default(&cfg, 960, 540);
        wh_camera_calibrate_boresight(&cfg, atof(argv[2]), atof(argv[3]),
                                      atof(argv[4]), atof(argv[5]));
        printf("Calibrated boresight offset: az=%+.2f deg, el=%+.2f deg\n",
               cfg.boresight_az_offset_deg, cfg.boresight_el_offset_deg);
        return 0;
    }

    print_usage();
    return 1;
}
