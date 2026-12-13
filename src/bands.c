#include "wifi_hunter/bands.h"

#include <stddef.h>

static const wh_band_info_t k_bands[] = {
    {
        WH_BAND_SUBGHZ_ISM,
        "SUBGHZ-ISM",
        "Sub-GHz ISM (300-698 MHz)",
        300.0, 698.0,
        false, true,
        "315/433 MHz RF audio bugs, remote switches, wireless mics, sub-GHz trackers"
    },
    {
        WH_BAND_SUBGHZ_ISM,
        "ISM-915",
        "902-928 MHz ISM / LoRa",
        902.0, 928.0,
        false, true,
        "915 MHz LoRa/FSK trackers, wireless sensors, covert telemetry bugs"
    },
    {
        WH_BAND_CELL_LOW,
        "CELL-LOW",
        "Low Cellular / GSM / LTE (698-960 MHz)",
        698.0, 960.0,
        false, true,
        "SIM-based cellular audio/GPS bugs, 850/900 MHz GSM transmitters"
    },
    {
        WH_BAND_ANALOG_1G2,
        "VID-1.2G",
        "1.2 GHz Analog Video Gap (1080-1380 MHz)",
        1080.0, 1380.0,
        false, true,
        "1.2/1.3 GHz covert analog pinhole cameras & long-range video links"
    },
    {
        WH_BAND_GPS_GNSS,
        "GNSS-L1",
        "GPS / GNSS Band (1559-1610 MHz)",
        1559.0, 1610.0,
        false, true,
        "GPS L1/GLONASS jammers or spoofers"
    },
    {
        WH_BAND_CELL_DECT_MID,
        "CELL-DECT",
        "Mid Cellular / DECT Gap (1710-2170 MHz)",
        1710.0, 2170.0,
        false, true,
        "LTE/PCS/AWS covert SIM bugs, 1.9 GHz DECT eavesdropping devices"
    },
    {
        WH_BAND_WIFI_2G4,
        "WIFI-2.4G",
        "2.4 GHz Wi-Fi / BLE / ISM (2400-2495 MHz)",
        2400.0, 2495.0,
        true, false,
        "Rogue 2.4 GHz APs, Evil Twins, hidden IP cams, BLE/AirTags, Zigbee, FHSS cams"
    },
    {
        WH_BAND_INTER_MID_GAP,
        "MID-GAP",
        "Inter-Wi-Fi Mid Gap (2495-5150 MHz)",
        2495.0, 5150.0,
        false, true,
        "2.6/3.5 GHz CBRS/LTE relays, 3.1-4.8 GHz UWB trackers, proprietary RF links"
    },
    {
        WH_BAND_WIFI_5G,
        "WIFI-5G",
        "5 GHz Wi-Fi UNII (5150-5850 MHz)",
        5150.0, 5850.0,
        true, false,
        "Dual-band rogue APs, 5 GHz hidden cameras, UNII-3 / 5.8 GHz shared transmitters"
    },
    {
        WH_BAND_FPV_5G8,
        "FPV-5.8G",
        "5.8 GHz Analog / FPV Video (5850-5945 MHz)",
        5850.0, 5945.0,
        false, true,
        "5.8 GHz covert analog spy cameras & FPV video transmitters"
    },
    {
        WH_BAND_WIFI_6G,
        "WIFI-6G",
        "6 GHz Wi-Fi 6E / 7 (5945-7125 MHz)",
        5945.0, 7125.0,
        true, false,
        "Rogue 6 GHz access points and unauthorized mesh backhauls"
    }
};

static const wh_band_info_t k_unknown_band = {
    WH_BAND_UNKNOWN,
    "OUT-OF-BAND",
    "Unclassified / Inter-Band RF",
    0.0, 0.0,
    false, true,
    "Unclassified non-Wi-Fi RF transmitter or harmonic/spurious emission"
};

const wh_band_info_t *wh_classify_frequency(double freq_mhz) {
    const size_t n = sizeof(k_bands) / sizeof(k_bands[0]);
    for (size_t i = 0; i < n; ++i) {
        if (freq_mhz >= k_bands[i].start_mhz && freq_mhz <= k_bands[i].end_mhz) {
            return &k_bands[i];
        }
    }
    return &k_unknown_band;
}

const wh_band_info_t *wh_get_band_table(size_t *out_count) {
    if (out_count != NULL) {
        *out_count = sizeof(k_bands) / sizeof(k_bands[0]);
    }
    return k_bands;
}

bool wh_is_non_wifi_interband(double freq_mhz) {
    const wh_band_info_t *b = wh_classify_frequency(freq_mhz);
    return b->is_interband_non_wifi;
}

double wh_wavelength_cm(double freq_mhz) {
    if (freq_mhz <= 0.0) {
        return 0.0;
    }
    /* c = 29,979.2458 MHz*cm */
    return 29979.2458 / freq_mhz;
}

double wh_approx_beamwidth_deg(double freq_mhz, double aperture_cm) {
    if (freq_mhz <= 0.0 || aperture_cm <= 0.0) {
        return 180.0;
    }
    double lambda_cm = wh_wavelength_cm(freq_mhz);
    /* Practical LPDA/patch half-power beamwidth ~ 70 * (lambda / D), clamped to realistic bounds */
    double bw = 70.0 * (lambda_cm / aperture_cm);
    if (bw < 12.0) {
        bw = 12.0;
    }
    if (bw > 120.0) {
        bw = 120.0;
    }
    return bw;
}
