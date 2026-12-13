#include "wifi_hunter/camera.h"

#include <math.h>
#include <string.h>

#define WH_DEG2RAD (3.14159265358979323846 / 180.0)
#define WH_RAD2DEG (180.0 / 3.14159265358979323846)

void wh_camera_config_default(wh_camera_config_t *cfg, int width, int height) {
    if (cfg == NULL) return;
    cfg->image_width = width;
    cfg->image_height = height;
    cfg->hfov_deg = 90.0;
    cfg->vfov_deg = 60.0;
    cfg->boresight_az_offset_deg = 0.0;
    cfg->boresight_el_offset_deg = 0.0;
}

bool wh_camera_project(const wh_camera_config_t *cfg, double az_deg, double el_deg,
                       int *out_u, int *out_v) {
    if (cfg == NULL || cfg->image_width <= 0 || cfg->image_height <= 0) {
        return false;
    }
    double adj_az = az_deg - cfg->boresight_az_offset_deg;
    double adj_el = el_deg - cfg->boresight_el_offset_deg;

    double half_h = tan(0.5 * cfg->hfov_deg * WH_DEG2RAD);
    double half_v = tan(0.5 * cfg->vfov_deg * WH_DEG2RAD);
    if (half_h <= 1e-9 || half_v <= 1e-9) {
        return false;
    }
    if (fabs(adj_az) >= 89.0 || fabs(adj_el) >= 89.0) {
        return false;
    }

    double nx = tan(adj_az * WH_DEG2RAD) / half_h; /* -1..+1 left..right */
    double ny = tan(adj_el * WH_DEG2RAD) / half_v; /* -1..+1 bottom..top */

    int u = (int)llround(0.5 * (nx + 1.0) * (double)(cfg->image_width - 1));
    int v = (int)llround(0.5 * (1.0 - ny) * (double)(cfg->image_height - 1));

    if (out_u != NULL) *out_u = u;
    if (out_v != NULL) *out_v = v;
    return (u >= 0 && u < cfg->image_width && v >= 0 && v < cfg->image_height);
}

bool wh_camera_unproject(const wh_camera_config_t *cfg, int u, int v,
                         double *out_az_deg, double *out_el_deg) {
    if (cfg == NULL || cfg->image_width <= 1 || cfg->image_height <= 1) {
        return false;
    }
    double nx = 2.0 * ((double)u / (double)(cfg->image_width - 1)) - 1.0;
    double ny = 1.0 - 2.0 * ((double)v / (double)(cfg->image_height - 1));

    double half_h = tan(0.5 * cfg->hfov_deg * WH_DEG2RAD);
    double half_v = tan(0.5 * cfg->vfov_deg * WH_DEG2RAD);

    double az = atan(nx * half_h) * WH_RAD2DEG + cfg->boresight_az_offset_deg;
    double el = atan(ny * half_v) * WH_RAD2DEG + cfg->boresight_el_offset_deg;

    if (out_az_deg != NULL) *out_az_deg = az;
    if (out_el_deg != NULL) *out_el_deg = el;
    return true;
}

void wh_camera_calibrate_boresight(wh_camera_config_t *cfg,
                                   double known_az_deg, double known_el_deg,
                                   double measured_rf_az_deg, double measured_rf_el_deg) {
    if (cfg == NULL) return;
    /* Offset satisfies: adj_az = measured_rf_az - offset == known_az */
    cfg->boresight_az_offset_deg = measured_rf_az_deg - known_az_deg;
    cfg->boresight_el_offset_deg = measured_rf_el_deg - known_el_deg;
}

void wh_rf_grid_init(wh_rf_grid_t *grid, size_t w, size_t h,
                     double hfov_deg, double vfov_deg, float floor_dbm) {
    if (grid == NULL) return;
    memset(grid, 0, sizeof(*grid));
    if (w < 2) w = 2;
    if (h < 2) h = 2;
    if (w > WH_GRID_MAX_W) w = WH_GRID_MAX_W;
    if (h > WH_GRID_MAX_H) h = WH_GRID_MAX_H;
    grid->grid_w = w;
    grid->grid_h = h;
    grid->az_min_deg = -0.5 * hfov_deg;
    grid->az_max_deg =  0.5 * hfov_deg;
    grid->el_min_deg = -0.5 * vfov_deg;
    grid->el_max_deg =  0.5 * vfov_deg;
    grid->floor_dbm = floor_dbm;
    grid->peak_dbm = floor_dbm;

    for (size_t y = 0; y < h; ++y) {
        for (size_t x = 0; x < w; ++x) {
            grid->dbm[y][x] = floor_dbm;
        }
    }
}

void wh_rf_grid_cell_angle(const wh_rf_grid_t *grid, size_t gx, size_t gy,
                           double *out_az_deg, double *out_el_deg) {
    if (grid == NULL) return;
    double tx = (grid->grid_w > 1) ? ((double)gx / (double)(grid->grid_w - 1)) : 0.5;
    double ty = (grid->grid_h > 1) ? ((double)gy / (double)(grid->grid_h - 1)) : 0.5;
    /* gy=0 corresponds to el_max (top of image), gy=grid_h-1 to el_min (bottom) */
    if (out_az_deg != NULL) {
        *out_az_deg = grid->az_min_deg + tx * (grid->az_max_deg - grid->az_min_deg);
    }
    if (out_el_deg != NULL) {
        *out_el_deg = grid->el_max_deg - ty * (grid->el_max_deg - grid->el_min_deg);
    }
}

void wh_rf_grid_stamp(wh_rf_grid_t *grid, double az_deg, double el_deg, float power_dbm) {
    if (grid == NULL || grid->grid_w < 2 || grid->grid_h < 2) return;
    double tx = (az_deg - grid->az_min_deg) / (grid->az_max_deg - grid->az_min_deg);
    double ty = (grid->el_max_deg - el_deg) / (grid->el_max_deg - grid->el_min_deg);
    if (tx < 0.0 || tx > 1.0 || ty < 0.0 || ty > 1.0) {
        return;
    }
    size_t gx = (size_t)llround(tx * (double)(grid->grid_w - 1));
    size_t gy = (size_t)llround(ty * (double)(grid->grid_h - 1));
    if (gx >= grid->grid_w) gx = grid->grid_w - 1;
    if (gy >= grid->grid_h) gy = grid->grid_h - 1;

    uint32_t n = grid->hits[gy][gx];
    if (n == 0) {
        grid->dbm[gy][gx] = power_dbm;
    } else {
        /* Peak-biased blend so bursty transmitters are not washed out by idle dwell samples */
        float prev = grid->dbm[gy][gx];
        grid->dbm[gy][gx] = (power_dbm > prev)
                                ? (0.35f * prev + 0.65f * power_dbm)
                                : (0.85f * prev + 0.15f * power_dbm);
    }
    grid->hits[gy][gx] = n + 1;
    if (grid->dbm[gy][gx] > grid->peak_dbm) {
        grid->peak_dbm = grid->dbm[gy][gx];
    }
}

float wh_rf_grid_sample_bilinear(const wh_rf_grid_t *grid, double az_deg, double el_deg) {
    if (grid == NULL || grid->grid_w < 2 || grid->grid_h < 2) {
        return -100.0f;
    }
    double tx = (az_deg - grid->az_min_deg) / (grid->az_max_deg - grid->az_min_deg);
    double ty = (grid->el_max_deg - el_deg) / (grid->el_max_deg - grid->el_min_deg);
    if (tx < 0.0) tx = 0.0;
    if (tx > 1.0) tx = 1.0;
    if (ty < 0.0) ty = 0.0;
    if (ty > 1.0) ty = 1.0;

    double fx = tx * (double)(grid->grid_w - 1);
    double fy = ty * (double)(grid->grid_h - 1);
    size_t x0 = (size_t)floor(fx);
    size_t y0 = (size_t)floor(fy);
    size_t x1 = (x0 + 1 < grid->grid_w) ? (x0 + 1) : x0;
    size_t y1 = (y0 + 1 < grid->grid_h) ? (y0 + 1) : y0;
    float dx = (float)(fx - (double)x0);
    float dy = (float)(fy - (double)y0);

    float v00 = grid->dbm[y0][x0];
    float v10 = grid->dbm[y0][x1];
    float v01 = grid->dbm[y1][x0];
    float v11 = grid->dbm[y1][x1];

    float top = v00 * (1.0f - dx) + v10 * dx;
    float bot = v01 * (1.0f - dx) + v11 * dx;
    return top * (1.0f - dy) + bot * dy;
}

static void convolve_gaussian_2d(const float in[WH_GRID_MAX_H][WH_GRID_MAX_W],
                                 float out[WH_GRID_MAX_H][WH_GRID_MAX_W],
                                 size_t w, size_t h, float sigma) {
    int rad = (int)ceilf(2.5f * sigma);
    if (rad < 1) rad = 1;
    if (rad > 6) rad = 6;

    float k1d[13];
    float ksum = 0.0f;
    for (int i = -rad; i <= rad; ++i) {
        float val = expf(-0.5f * (float)(i * i) / (sigma * sigma));
        k1d[i + rad] = val;
        ksum += val;
    }
    for (int i = 0; i <= 2 * rad; ++i) {
        k1d[i] /= ksum;
    }

    static float tmp[WH_GRID_MAX_H][WH_GRID_MAX_W];
    /* Horizontal pass */
    for (size_t y = 0; y < h; ++y) {
        for (size_t x = 0; x < w; ++x) {
            float acc = 0.0f;
            for (int dx = -rad; dx <= rad; ++dx) {
                int sx = (int)x + dx;
                if (sx < 0) sx = 0;
                if (sx >= (int)w) sx = (int)w - 1;
                acc += in[y][sx] * k1d[dx + rad];
            }
            tmp[y][x] = acc;
        }
    }
    /* Vertical pass */
    for (size_t y = 0; y < h; ++y) {
        for (size_t x = 0; x < w; ++x) {
            float acc = 0.0f;
            for (int dy = -rad; dy <= rad; ++dy) {
                int sy = (int)y + dy;
                if (sy < 0) sy = 0;
                if (sy >= (int)h) sy = (int)h - 1;
                acc += tmp[sy][x] * k1d[dy + rad];
            }
            out[y][x] = acc;
        }
    }
}

void wh_rf_grid_deconvolve(wh_rf_grid_t *grid, float psf_sigma_cells, int iterations) {
    if (grid == NULL || psf_sigma_cells <= 0.2f || iterations <= 0) {
        return;
    }
    size_t w = grid->grid_w;
    size_t h = grid->grid_h;

    static float obs[WH_GRID_MAX_H][WH_GRID_MAX_W];
    static float est[WH_GRID_MAX_H][WH_GRID_MAX_W];
    static float blurred[WH_GRID_MAX_H][WH_GRID_MAX_W];
    static float ratio[WH_GRID_MAX_H][WH_GRID_MAX_W];
    static float corr[WH_GRID_MAX_H][WH_GRID_MAX_W];

    /* Pre-smooth raw measurements slightly so 0.5-1 dB sensor noise does not amplify in R-L */
    static float raw_lin[WH_GRID_MAX_H][WH_GRID_MAX_W];
    float peak_lin = 1e-12f;
    for (size_t y = 0; y < h; ++y) {
        for (size_t x = 0; x < w; ++x) {
            float excess_db = grid->dbm[y][x] - grid->floor_dbm;
            if (excess_db < 0.0f) excess_db = 0.0f;
            float lin = powf(10.0f, excess_db / 12.0f) - 1.0f;
            if (lin < 1e-4f) lin = 1e-4f;
            raw_lin[y][x] = lin;
            if (lin > peak_lin) peak_lin = lin;
        }
    }
    convolve_gaussian_2d(raw_lin, obs, w, h, 1.0f);
    for (size_t y = 0; y < h; ++y) {
        for (size_t x = 0; x < w; ++x) {
            est[y][x] = obs[y][x];
        }
    }

    for (int it = 0; it < iterations; ++it) {
        convolve_gaussian_2d(est, blurred, w, h, psf_sigma_cells);
        for (size_t y = 0; y < h; ++y) {
            for (size_t x = 0; x < w; ++x) {
                ratio[y][x] = obs[y][x] / (blurred[y][x] + 1e-5f);
            }
        }
        convolve_gaussian_2d(ratio, corr, w, h, psf_sigma_cells);
        for (size_t y = 0; y < h; ++y) {
            for (size_t x = 0; x < w; ++x) {
                est[y][x] *= corr[y][x];
                if (est[y][x] < 1e-4f) est[y][x] = 1e-4f;
            }
        }
    }

    /* Rescale sharpened peak back to preserve true dBm dynamic range */
    float new_peak = 1e-12f;
    for (size_t y = 0; y < h; ++y) {
        for (size_t x = 0; x < w; ++x) {
            if (est[y][x] > new_peak) new_peak = est[y][x];
        }
    }
    float scale = peak_lin / new_peak;
    grid->peak_dbm = grid->floor_dbm;
    for (size_t y = 0; y < h; ++y) {
        for (size_t x = 0; x < w; ++x) {
            float lin = est[y][x] * scale;
            float db = grid->floor_dbm + 12.0f * log10f(lin + 1.0f);
            grid->dbm[y][x] = db;
            if (db > grid->peak_dbm) grid->peak_dbm = db;
        }
    }
}

size_t wh_rf_grid_find_hotspots(const wh_rf_grid_t *grid, const wh_camera_config_t *cfg,
                                float min_above_floor_db, wh_hotspot_t *out, size_t max_out) {
    if (grid == NULL || out == NULL || max_out == 0) {
        return 0;
    }
    wh_hotspot_t candidates[WH_GRID_MAX_W * WH_GRID_MAX_H];
    size_t cand_count = 0;
    float thresh = grid->floor_dbm + min_above_floor_db;
    float dynamic_floor = grid->peak_dbm - 20.0f;
    if (dynamic_floor > thresh) {
        thresh = dynamic_floor;
    }

    /* Light 3x3 smoothed field for noise-immune local maximum detection */
    static float smooth[WH_GRID_MAX_H][WH_GRID_MAX_W];
    convolve_gaussian_2d(grid->dbm, smooth, grid->grid_w, grid->grid_h, 0.9f);

    for (size_t y = 1; y + 1 < grid->grid_h; ++y) {
        for (size_t x = 1; x + 1 < grid->grid_w; ++x) {
            float v = smooth[y][x];
            if (v < thresh) continue;

            bool is_max = true;
            for (int dy = -1; dy <= 1 && is_max; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    if (smooth[(size_t)((int)y + dy)][(size_t)((int)x + dx)] > v) {
                        is_max = false;
                        break;
                    }
                }
            }
            if (!is_max) continue;

            double az = 0.0, el = 0.0;
            wh_rf_grid_cell_angle(grid, x, y, &az, &el);
            int u = 0, px_v = 0;
            if (cfg != NULL) {
                wh_camera_project(cfg, az, el, &u, &px_v);
            }
            candidates[cand_count].az_deg = az;
            candidates[cand_count].el_deg = el;
            candidates[cand_count].power_dbm = grid->dbm[y][x];
            candidates[cand_count].pixel_u = u;
            candidates[cand_count].pixel_v = px_v;
            cand_count++;
        }
    }

    /* Simple descending sort by power_dbm */
    for (size_t i = 0; i < cand_count; ++i) {
        for (size_t j = i + 1; j < cand_count; ++j) {
            if (candidates[j].power_dbm > candidates[i].power_dbm) {
                wh_hotspot_t tmp = candidates[i];
                candidates[i] = candidates[j];
                candidates[j] = tmp;
            }
        }
    }

    /* Non-maximum angular suppression (within 18 degrees to suppress broad lobe shoulders) */
    size_t kept = 0;
    for (size_t i = 0; i < cand_count && kept < max_out; ++i) {
        bool too_close = false;
        for (size_t k = 0; k < kept; ++k) {
            double daz = candidates[i].az_deg - out[k].az_deg;
            double del = candidates[i].el_deg - out[k].el_deg;
            if (sqrt(daz * daz + del * del) < 18.0) {
                too_close = true;
                break;
            }
        }
        if (!too_close) {
            out[kept++] = candidates[i];
        }
    }
    return kept;
}

void wh_colormap_thermal(float t, uint8_t *r, uint8_t *g, uint8_t *b) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;

    /* 5-stop Inferno-like perceptual thermal palette: indigo -> magenta -> red-orange -> yellow -> white */
    static const float stops[5][3] = {
        {  20.0f,  15.0f,  95.0f },
        { 140.0f,  35.0f, 145.0f },
        { 235.0f,  75.0f,  35.0f },
        { 255.0f, 200.0f,  30.0f },
        { 255.0f, 255.0f, 225.0f }
    };
    float scaled = t * 4.0f;
    int idx = (int)floorf(scaled);
    if (idx >= 4) idx = 3;
    float frac = scaled - (float)idx;

    float rf = stops[idx][0] + frac * (stops[idx + 1][0] - stops[idx][0]);
    float gf = stops[idx][1] + frac * (stops[idx + 1][1] - stops[idx][1]);
    float bf = stops[idx][2] + frac * (stops[idx + 1][2] - stops[idx][2]);

    *r = (uint8_t)rf;
    *g = (uint8_t)gf;
    *b = (uint8_t)bf;
}

void wh_camera_composite_overlay(const wh_camera_config_t *cfg, const wh_rf_grid_t *grid,
                                 uint8_t *rgb_image, float min_display_db_above_floor,
                                 float max_alpha) {
    if (cfg == NULL || grid == NULL || rgb_image == NULL) {
        return;
    }
    float low = grid->floor_dbm + min_display_db_above_floor;
    float high = grid->peak_dbm;
    /* Keep optical background clear by mapping only the top 20 dB dynamic range below peak */
    float top_window = high - 20.0f;
    if (top_window > low) {
        low = top_window;
    }
    if (high < low + 8.0f) {
        high = low + 8.0f;
    }

    for (int v = 0; v < cfg->image_height; ++v) {
        for (int u = 0; u < cfg->image_width; ++u) {
            double az = 0.0, el = 0.0;
            wh_camera_unproject(cfg, u, v, &az, &el);
            float p = wh_rf_grid_sample_bilinear(grid, az, el);
            if (p <= low) {
                continue;
            }
            float t = (p - low) / (high - low);
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;

            uint8_t cr = 0, cg = 0, cb = 0;
            wh_colormap_thermal(t, &cr, &cg, &cb);
            float a = max_alpha * powf(t, 0.75f);

            size_t idx = ((size_t)v * (size_t)cfg->image_width + (size_t)u) * 3u;
            rgb_image[idx + 0] = (uint8_t)((1.0f - a) * (float)rgb_image[idx + 0] + a * (float)cr);
            rgb_image[idx + 1] = (uint8_t)((1.0f - a) * (float)rgb_image[idx + 1] + a * (float)cg);
            rgb_image[idx + 2] = (uint8_t)((1.0f - a) * (float)rgb_image[idx + 2] + a * (float)cb);
        }
    }
}

float wh_geiger_freq_hz(float power_dbm, float floor_dbm) {
    float span = 60.0f;
    float norm = (power_dbm - floor_dbm) / span;
    if (norm < 0.0f) norm = 0.0f;
    if (norm > 1.0f) norm = 1.0f;
    return 220.0f + norm * (2400.0f - 220.0f);
}
