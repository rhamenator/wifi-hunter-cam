#include "wifi_hunter/detector.h"

#include <stdio.h>
#include <string.h>

void wh_detector_init(wh_detector_t *det) {
    if (det == NULL) {
        return;
    }
    memset(det, 0, sizeof(*det));
    for (size_t i = 0; i < WH_MAX_SPECTRUM_BINS; ++i) {
        det->baseline_dbm[i] = -95.0f;
    }
    det->spike_threshold_db = 12.0f;
    det->csi_motion_threshold = 0.22f;
    det->high_duty_data_frames = 25u;
    wh_csi_tracker_init(&det->csi_tracker);
}

bool wh_detector_allow_mac(wh_detector_t *det, const uint8_t mac[6],
                           const char *ssid, uint8_t expected_channel) {
    if (det == NULL || mac == NULL) {
        return false;
    }
    for (size_t i = 0; i < det->allow_count; ++i) {
        if (memcmp(det->allowlist[i].mac, mac, 6) == 0) {
            if (ssid != NULL && ssid[0] != '\0') {
                strncpy(det->allowlist[i].ssid, ssid, WH_MAX_SSID_LEN);
                det->allowlist[i].ssid[WH_MAX_SSID_LEN] = '\0';
                det->allowlist[i].has_ssid = true;
            }
            det->allowlist[i].expected_channel = expected_channel;
            return true;
        }
    }
    if (det->allow_count >= WH_MAX_ALLOWLIST) {
        return false;
    }
    wh_allow_entry_t *e = &det->allowlist[det->allow_count++];
    memset(e, 0, sizeof(*e));
    memcpy(e->mac, mac, 6);
    if (ssid != NULL && ssid[0] != '\0') {
        strncpy(e->ssid, ssid, WH_MAX_SSID_LEN);
        e->ssid[WH_MAX_SSID_LEN] = '\0';
        e->has_ssid = true;
    }
    e->expected_channel = expected_channel;
    return true;
}

bool wh_detector_is_allowed_mac(const wh_detector_t *det, const uint8_t mac[6]) {
    if (det == NULL || mac == NULL) {
        return false;
    }
    for (size_t i = 0; i < det->allow_count; ++i) {
        if (memcmp(det->allowlist[i].mac, mac, 6) == 0) {
            return true;
        }
    }
    return false;
}

void wh_detector_set_learning(wh_detector_t *det, bool enabled) {
    if (det != NULL) {
        det->learning_mode = enabled;
    }
}

static bool is_known_protected_ssid(const wh_detector_t *det, const char *ssid) {
    if (ssid == NULL || ssid[0] == '\0') {
        return false;
    }
    for (size_t i = 0; i < det->allow_count; ++i) {
        if (det->allowlist[i].has_ssid && strcmp(det->allowlist[i].ssid, ssid) == 0) {
            return true;
        }
    }
    return false;
}

static wh_mac_track_t *find_or_create_track(wh_detector_t *det, const uint8_t mac[6]) {
    for (size_t i = 0; i < det->track_count; ++i) {
        if (memcmp(det->tracks[i].mac, mac, 6) == 0) {
            return &det->tracks[i];
        }
    }
    if (det->track_count >= WH_MAX_TRACKED_MACS) {
        return NULL;
    }
    wh_mac_track_t *t = &det->tracks[det->track_count++];
    memset(t, 0, sizeof(*t));
    memcpy(t->mac, mac, 6);
    for (size_t n = 0; n < WH_MAX_TRACKED_NODES; ++n) {
        t->node_rssi[n] = -127;
    }
    return t;
}

uint8_t wh_detector_strongest_node(const wh_detector_t *det, const uint8_t mac[6],
                                   int8_t *out_best_rssi) {
    if (out_best_rssi != NULL) {
        *out_best_rssi = -127;
    }
    if (det == NULL || mac == NULL) {
        return 0;
    }
    for (size_t i = 0; i < det->track_count; ++i) {
        if (memcmp(det->tracks[i].mac, mac, 6) == 0) {
            uint8_t best_node = 0;
            int8_t best_rssi = -127;
            for (size_t n = 0; n < WH_MAX_TRACKED_NODES; ++n) {
                if (det->tracks[i].node_seen[n] && det->tracks[i].node_rssi[n] > best_rssi) {
                    best_rssi = det->tracks[i].node_rssi[n];
                    best_node = (uint8_t)(n + 1);
                }
            }
            if (out_best_rssi != NULL) {
                *out_best_rssi = best_rssi;
            }
            return best_node;
        }
    }
    return 0;
}

bool wh_detector_ingest_wifi(wh_detector_t *det, const wh_wifi_obs_t *obs,
                             wh_rogue_alert_t *out_alert) {
    if (det == NULL || obs == NULL) {
        return false;
    }

    if (det->learning_mode) {
        wh_detector_allow_mac(det, obs->src_mac, obs->ssid, obs->channel);
        return false;
    }

    wh_mac_track_t *track = find_or_create_track(det, obs->src_mac);
    if (track != NULL) {
        track->frame_count++;
        if (obs->frame_type == 2) {
            track->data_frame_count++;
        }
        track->last_channel = obs->channel;
        if (obs->ssid[0] != '\0') {
            strncpy(track->last_ssid, obs->ssid, WH_MAX_SSID_LEN);
            track->last_ssid[WH_MAX_SSID_LEN] = '\0';
        }
        if (obs->node_id >= 1 && obs->node_id <= WH_MAX_TRACKED_NODES) {
            size_t idx = (size_t)(obs->node_id - 1);
            track->node_rssi[idx] = obs->rssi_dbm;
            track->node_seen[idx] = true;
        }
    }

    double freq_mhz = (obs->freq_mhz > 0.0) ? obs->freq_mhz : wh_wifi_channel_to_mhz(obs->channel);
    const wh_band_info_t *band = wh_classify_frequency(freq_mhz);
    bool allowed = wh_detector_is_allowed_mac(det, obs->src_mac);

    wh_rogue_alert_t alert;
    memset(&alert, 0, sizeof(alert));
    alert.freq_mhz = freq_mhz;
    alert.signal_dbm = (float)obs->rssi_dbm;
    memcpy(alert.mac, obs->src_mac, 6);
    strncpy(alert.ssid, obs->ssid, WH_MAX_SSID_LEN);
    strncpy(alert.band_name, band->short_name, sizeof(alert.band_name) - 1);
    alert.strongest_node_id = wh_detector_strongest_node(det, obs->src_mac, NULL);

    char mac_str[18];
    wh_format_mac(obs->src_mac, mac_str);

    /* 1. Evil Twin check: protected SSID broadcast by unauthorized MAC */
    if (!allowed && obs->ssid[0] != '\0' && is_known_protected_ssid(det, obs->ssid)) {
        alert.type = WH_ALERT_EVIL_TWIN;
        alert.severity = 3;
        snprintf(alert.detail, sizeof(alert.detail),
                 "Evil Twin SSID '%s' from unallowlisted MAC %s on ch %u (%d dBm)",
                 obs->ssid, mac_str, (unsigned)obs->channel, (int)obs->rssi_dbm);
        if (out_alert != NULL) *out_alert = alert;
        return true;
    }

    /* 2. Hidden SSID from unknown MAC */
    if (!allowed && (obs->flags & WH_FLAG_HIDDEN_SSID) != 0u) {
        alert.type = WH_ALERT_HIDDEN_SSID;
        alert.severity = 3;
        snprintf(alert.detail, sizeof(alert.detail),
                 "Hidden-SSID AP from unknown MAC %s on ch %u (%d dBm)",
                 mac_str, (unsigned)obs->channel, (int)obs->rssi_dbm);
        if (out_alert != NULL) *out_alert = alert;
        return true;
    }

    /* 3. Sustained high-duty data stream from unknown MAC (hidden Wi-Fi camera signature) */
    if (!allowed && track != NULL && track->data_frame_count >= det->high_duty_data_frames) {
        alert.type = WH_ALERT_HIGH_DUTY_STREAM;
        alert.severity = 3;
        snprintf(alert.detail, sizeof(alert.detail),
                 "High-duty data stream (%u frames) from unknown MAC %s on ch %u (%d dBm)",
                 (unsigned)track->data_frame_count, mac_str, (unsigned)obs->channel,
                 (int)obs->rssi_dbm);
        if (out_alert != NULL) *out_alert = alert;
        return true;
    }

    /* 4. CSI motion/disturbance anomaly (works even on allowlisted link, per the video) */
    if ((obs->flags & WH_FLAG_HAS_CSI) != 0u && obs->csi_len >= 4) {
        wh_csi_features_t feat;
        wh_csi_extract(obs->csi_iq, obs->csi_len, &feat);
        float motion = wh_csi_tracker_update(&det->csi_tracker, &feat);
        if (motion >= det->csi_motion_threshold) {
            alert.type = WH_ALERT_CSI_MOTION_ANOMALY;
            alert.severity = 2;
            alert.delta_db = motion * 100.0f;
            snprintf(alert.detail, sizeof(alert.detail),
                     "CSI subcarrier disturbance score=%.2f (LOS=%.2f) on ch %u",
                     motion, feat.direct_path_ratio, (unsigned)obs->channel);
            if (out_alert != NULL) *out_alert = alert;
            return true;
        }
    }

    /* 5. Any other strong unallowlisted Wi-Fi emitter */
    if (!allowed && obs->rssi_dbm > -75) {
        alert.type = WH_ALERT_UNKNOWN_WIFI_EMITTER;
        alert.severity = 2;
        snprintf(alert.detail, sizeof(alert.detail),
                 "Unknown Wi-Fi emitter %s (%s) on ch %u (%d dBm)",
                 mac_str, obs->ssid[0] ? obs->ssid : "<client/probe>",
                 (unsigned)obs->channel, (int)obs->rssi_dbm);
        if (out_alert != NULL) *out_alert = alert;
        return true;
    }

    return false;
}

bool wh_detector_ingest_spectrum_bin(wh_detector_t *det, const wh_spectrum_bin_t *bin,
                                     wh_rogue_alert_t *out_alert) {
    if (det == NULL || bin == NULL) {
        return false;
    }
    if (bin->freq_mhz < WH_SPECTRUM_MIN_MHZ) {
        return false;
    }
    size_t idx = (size_t)((bin->freq_mhz - WH_SPECTRUM_MIN_MHZ) / WH_SPECTRUM_BIN_MHZ);
    if (idx >= WH_MAX_SPECTRUM_BINS) {
        return false;
    }

    if (det->learning_mode || det->baseline_hits[idx] == 0) {
        if (det->baseline_hits[idx] == 0) {
            det->baseline_dbm[idx] = bin->power_dbm;
        } else {
            /* Track conservative ambient floor via slow EMA */
            det->baseline_dbm[idx] = 0.85f * det->baseline_dbm[idx] + 0.15f * bin->power_dbm;
        }
        det->baseline_hits[idx]++;
        return false;
    }

    float delta = bin->power_dbm - det->baseline_dbm[idx];
    if (delta >= det->spike_threshold_db) {
        const wh_band_info_t *band = wh_classify_frequency(bin->freq_mhz);
        if (out_alert != NULL) {
            memset(out_alert, 0, sizeof(*out_alert));
            out_alert->type = WH_ALERT_INTERBAND_RF_SPIKE;
            out_alert->severity = band->is_interband_non_wifi ? 3 : 2;
            out_alert->freq_mhz = bin->freq_mhz;
            out_alert->signal_dbm = bin->power_dbm;
            out_alert->delta_db = delta;
            strncpy(out_alert->band_name, band->short_name, sizeof(out_alert->band_name) - 1);
            snprintf(out_alert->detail, sizeof(out_alert->detail),
                     "%s spike at %.2f MHz: %.1f dBm (+%.1f dB over floor) — %s",
                     band->is_interband_non_wifi ? "Non-Wi-Fi inter-band" : "In-band RF",
                     bin->freq_mhz, bin->power_dbm, delta, band->label);
        }
        return true;
    }

    return false;
}

const char *wh_alert_type_name(wh_alert_type_t type) {
    switch (type) {
        case WH_ALERT_UNKNOWN_WIFI_EMITTER: return "UNKNOWN_WIFI";
        case WH_ALERT_EVIL_TWIN:            return "EVIL_TWIN";
        case WH_ALERT_HIDDEN_SSID:          return "HIDDEN_SSID";
        case WH_ALERT_HIGH_DUTY_STREAM:     return "HIGH_DUTY_CAM";
        case WH_ALERT_INTERBAND_RF_SPIKE:   return "INTERBAND_SPIKE";
        case WH_ALERT_CSI_MOTION_ANOMALY:   return "CSI_MOTION";
        default:                            return "NONE";
    }
}
