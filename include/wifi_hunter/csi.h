#ifndef WIFI_HUNTER_CSI_H
#define WIFI_HUNTER_CSI_H

#include <stddef.h>
#include <stdint.h>

#include "wifi_hunter/protocol.h"

typedef struct {
    size_t count;
    float  amplitude[WH_MAX_SUBCARRIERS];
    float  phase_rad[WH_MAX_SUBCARRIERS];
    float  mean_amp;
    float  std_amp;
    float  phase_slope_rad_per_sc;
    float  direct_path_ratio; /* 0..1 heuristic: higher = cleaner LOS, lower = heavy multipath */
} wh_csi_features_t;

typedef struct {
    float  ema_amp[WH_MAX_SUBCARRIERS];
    size_t subcarrier_count;
    uint32_t sample_count;
    float  last_motion_score;
} wh_csi_tracker_t;

void  wh_csi_extract(const int8_t *iq_bytes, size_t iq_len, wh_csi_features_t *out);
void  wh_csi_tracker_init(wh_csi_tracker_t *tracker);
float wh_csi_tracker_update(wh_csi_tracker_t *tracker, const wh_csi_features_t *feat);

#endif /* WIFI_HUNTER_CSI_H */
