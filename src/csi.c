#include "wifi_hunter/csi.h"

#include <math.h>
#include <string.h>

#define WH_PI_F 3.14159265358979323846f

void wh_csi_extract(const int8_t *iq_bytes, size_t iq_len, wh_csi_features_t *out) {
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (iq_bytes == NULL || iq_len < 2) {
        return;
    }

    size_t n = iq_len / 2;
    if (n > WH_MAX_SUBCARRIERS) {
        n = WH_MAX_SUBCARRIERS;
    }
    out->count = n;

    double sum_amp = 0.0;
    for (size_t i = 0; i < n; ++i) {
        /* ESP32 CSI layout: [imag, real] signed int8 pairs */
        float im = (float)iq_bytes[2 * i];
        float re = (float)iq_bytes[2 * i + 1];
        float amp = sqrtf(re * re + im * im);
        float ph = atan2f(im, re);
        out->amplitude[i] = amp;
        out->phase_rad[i] = ph;
        sum_amp += (double)amp;
    }

    out->mean_amp = (float)(sum_amp / (double)n);

    double var = 0.0;
    for (size_t i = 0; i < n; ++i) {
        double d = (double)out->amplitude[i] - (double)out->mean_amp;
        var += d * d;
    }
    out->std_amp = (float)sqrt(var / (double)n);

    /* Unwrap phase and compute linear slope (proxy for residual propagation delay / ToF) */
    if (n >= 2) {
        float unwrapped[WH_MAX_SUBCARRIERS];
        unwrapped[0] = out->phase_rad[0];
        for (size_t i = 1; i < n; ++i) {
            float delta = out->phase_rad[i] - out->phase_rad[i - 1];
            while (delta > WH_PI_F) {
                delta -= 2.0f * WH_PI_F;
            }
            while (delta < -WH_PI_F) {
                delta += 2.0f * WH_PI_F;
            }
            unwrapped[i] = unwrapped[i - 1] + delta;
        }

        double mean_x = 0.5 * (double)(n - 1);
        double mean_y = 0.0;
        for (size_t i = 0; i < n; ++i) {
            mean_y += (double)unwrapped[i];
        }
        mean_y /= (double)n;

        double num = 0.0;
        double den = 0.0;
        for (size_t i = 0; i < n; ++i) {
            double dx = (double)i - mean_x;
            double dy = (double)unwrapped[i] - mean_y;
            num += dx * dy;
            den += dx * dx;
        }
        if (den > 1e-9) {
            out->phase_slope_rad_per_sc = (float)(num / den);
        }
    }

    /* Frequency-flatness heuristic: flat subcarrier amplitude => strong direct LOS path */
    if (out->mean_amp > 1e-3f) {
        float cv = out->std_amp / out->mean_amp;
        float ratio = 1.0f / (1.0f + cv);
        if (ratio < 0.0f) ratio = 0.0f;
        if (ratio > 1.0f) ratio = 1.0f;
        out->direct_path_ratio = ratio;
    }
}

void wh_csi_tracker_init(wh_csi_tracker_t *tracker) {
    if (tracker == NULL) {
        return;
    }
    memset(tracker, 0, sizeof(*tracker));
}

float wh_csi_tracker_update(wh_csi_tracker_t *tracker, const wh_csi_features_t *feat) {
    if (tracker == NULL || feat == NULL || feat->count == 0) {
        return 0.0f;
    }

    if (tracker->sample_count == 0 || tracker->subcarrier_count != feat->count) {
        for (size_t i = 0; i < feat->count; ++i) {
            tracker->ema_amp[i] = feat->amplitude[i];
        }
        tracker->subcarrier_count = feat->count;
        tracker->sample_count = 1;
        tracker->last_motion_score = 0.0f;
        return 0.0f;
    }

    const float alpha = 0.15f;
    double diff_sq = 0.0;
    double ref_sq = 0.0;

    for (size_t i = 0; i < feat->count; ++i) {
        double d = (double)feat->amplitude[i] - (double)tracker->ema_amp[i];
        diff_sq += d * d;
        ref_sq += (double)tracker->ema_amp[i] * (double)tracker->ema_amp[i];
        tracker->ema_amp[i] = (1.0f - alpha) * tracker->ema_amp[i] + alpha * feat->amplitude[i];
    }

    tracker->sample_count++;
    float score = 0.0f;
    if (ref_sq > 1e-6) {
        score = (float)sqrt(diff_sq / ref_sq);
    }
    tracker->last_motion_score = score;
    return score;
}
