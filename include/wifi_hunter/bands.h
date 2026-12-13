#ifndef WIFI_HUNTER_BANDS_H
#define WIFI_HUNTER_BANDS_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    WH_BAND_UNKNOWN = 0,
    WH_BAND_SUBGHZ_ISM,      /* 300 - 960 MHz (315/433/868/915 MHz bugs, LoRa, wireless mics) */
    WH_BAND_CELL_LOW,        /* 698 - 960 MHz (LTE/GSM bugs) */
    WH_BAND_ANALOG_1G2,      /* 1080 - 1380 MHz (1.2 GHz covert analog cameras) */
    WH_BAND_GPS_GNSS,        /* 1559 - 1610 MHz (GPS L1 / GLONASS jammers) */
    WH_BAND_CELL_DECT_MID,   /* 1710 - 2170 MHz (LTE/AWS/PCS/DECT bugs) */
    WH_BAND_WIFI_2G4,        /* 2400 - 2495 MHz (802.11b/g/n/ax + BLE/Zigbee/FHSS overlap) */
    WH_BAND_INTER_MID_GAP,   /* 2500 - 5150 MHz (CBRS/LTE/UWB/proprietary telemetry between Wi-Fi) */
    WH_BAND_WIFI_5G,         /* 5150 - 5850 MHz (802.11a/n/ac/ax UNII-1/2/2e/3) */
    WH_BAND_FPV_5G8,         /* 5645 - 5945 MHz (5.8 GHz analog/FPV hidden cameras & drones) */
    WH_BAND_WIFI_6G          /* 5925 - 7125 MHz (Wi-Fi 6E / 7) */
} wh_band_id_t;

typedef struct {
    wh_band_id_t id;
    const char  *short_name;
    const char  *label;
    double       start_mhz;
    double       end_mhz;
    bool         is_wifi;
    bool         is_interband_non_wifi;
    const char  *typical_rogue_sources;
} wh_band_info_t;

const wh_band_info_t *wh_classify_frequency(double freq_mhz);
const wh_band_info_t *wh_get_band_table(size_t *out_count);
bool                  wh_is_non_wifi_interband(double freq_mhz);
double                wh_wavelength_cm(double freq_mhz);
double                wh_approx_beamwidth_deg(double freq_mhz, double aperture_cm);

#endif /* WIFI_HUNTER_BANDS_H */
