#ifndef WIFI_HUNTER_DETECTOR_H
#define WIFI_HUNTER_DETECTOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wifi_hunter/bands.h"
#include "wifi_hunter/csi.h"
#include "wifi_hunter/protocol.h"

#define WH_MAX_ALLOWLIST       256u
#define WH_MAX_KNOWN_SSIDS     64u
#define WH_MAX_SPECTRUM_BINS   6000u /* 1 MHz bins from 100 MHz to 6100 MHz */
#define WH_SPECTRUM_MIN_MHZ    100.0
#define WH_SPECTRUM_BIN_MHZ    1.0
#define WH_MAX_TRACKED_NODES   8u
#define WH_MAX_TRACKED_MACS    256u

typedef enum {
    WH_ALERT_NONE = 0,
    WH_ALERT_UNKNOWN_WIFI_EMITTER,
    WH_ALERT_EVIL_TWIN,
    WH_ALERT_HIDDEN_SSID,
    WH_ALERT_HIGH_DUTY_STREAM,
    WH_ALERT_INTERBAND_RF_SPIKE,
    WH_ALERT_CSI_MOTION_ANOMALY
} wh_alert_type_t;

typedef struct {
    wh_alert_type_t type;
    uint8_t         severity; /* 1=info, 2=warn, 3=high */
    double          freq_mhz;
    float           signal_dbm;
    float           delta_db;
    uint8_t         mac[6];
    char            ssid[WH_MAX_SSID_LEN + 1];
    char            band_name[32];
    char            detail[160];
    uint8_t         strongest_node_id;
} wh_rogue_alert_t;

typedef struct {
    uint8_t  mac[6];
    char     ssid[WH_MAX_SSID_LEN + 1];
    uint8_t  expected_channel;
    bool     has_ssid;
} wh_allow_entry_t;

typedef struct {
    uint8_t  mac[6];
    uint32_t frame_count;
    uint32_t data_frame_count;
    int8_t   node_rssi[WH_MAX_TRACKED_NODES];
    bool     node_seen[WH_MAX_TRACKED_NODES];
    uint8_t  last_channel;
    char     last_ssid[WH_MAX_SSID_LEN + 1];
} wh_mac_track_t;

typedef struct {
    wh_allow_entry_t allowlist[WH_MAX_ALLOWLIST];
    size_t           allow_count;

    wh_mac_track_t   tracks[WH_MAX_TRACKED_MACS];
    size_t           track_count;

    /* Per-1MHz wideband ambient baseline (100..6100 MHz) */
    float            baseline_dbm[WH_MAX_SPECTRUM_BINS];
    uint32_t         baseline_hits[WH_MAX_SPECTRUM_BINS];
    bool             learning_mode;

    /* Thresholds */
    float            spike_threshold_db;
    float            csi_motion_threshold;
    uint32_t         high_duty_data_frames;

    wh_csi_tracker_t csi_tracker;
} wh_detector_t;

void        wh_detector_init(wh_detector_t *det);
bool        wh_detector_allow_mac(wh_detector_t *det, const uint8_t mac[6],
                                  const char *ssid, uint8_t expected_channel);
bool        wh_detector_is_allowed_mac(const wh_detector_t *det, const uint8_t mac[6]);
void        wh_detector_set_learning(wh_detector_t *det, bool enabled);

/* Returns true if an alert was raised and written to *out_alert */
bool        wh_detector_ingest_wifi(wh_detector_t *det, const wh_wifi_obs_t *obs,
                                    wh_rogue_alert_t *out_alert);
bool        wh_detector_ingest_spectrum_bin(wh_detector_t *det, const wh_spectrum_bin_t *bin,
                                            wh_rogue_alert_t *out_alert);

/* Multi-node zone localization: returns node_id (1..WH_MAX_TRACKED_NODES) with highest RSSI, or 0 */
uint8_t     wh_detector_strongest_node(const wh_detector_t *det, const uint8_t mac[6],
                                       int8_t *out_best_rssi);
const char *wh_alert_type_name(wh_alert_type_t type);

#endif /* WIFI_HUNTER_DETECTOR_H */
