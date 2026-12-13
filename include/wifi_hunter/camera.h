#ifndef WIFI_HUNTER_CAMERA_H
#define WIFI_HUNTER_CAMERA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WH_GRID_MAX_W   64u
#define WH_GRID_MAX_H   48u
#define WH_MAX_HOTSPOTS 8u

typedef struct {
    int    image_width;
    int    image_height;
    double hfov_deg;
    double vfov_deg;
    double boresight_az_offset_deg;
    double boresight_el_offset_deg;
} wh_camera_config_t;

typedef struct {
    size_t   grid_w;
    size_t   grid_h;
    double   az_min_deg;
    double   az_max_deg;
    double   el_min_deg;
    double   el_max_deg;
    float    dbm[WH_GRID_MAX_H][WH_GRID_MAX_W];
    uint32_t hits[WH_GRID_MAX_H][WH_GRID_MAX_W];
    float    floor_dbm;
    float    peak_dbm;
} wh_rf_grid_t;

typedef struct {
    double az_deg;
    double el_deg;
    float  power_dbm;
    int    pixel_u;
    int    pixel_v;
} wh_hotspot_t;

void   wh_camera_config_default(wh_camera_config_t *cfg, int width, int height);
bool   wh_camera_project(const wh_camera_config_t *cfg, double az_deg, double el_deg,
                         int *out_u, int *out_v);
bool   wh_camera_unproject(const wh_camera_config_t *cfg, int u, int v,
                           double *out_az_deg, double *out_el_deg);
void   wh_camera_calibrate_boresight(wh_camera_config_t *cfg,
                                     double known_az_deg, double known_el_deg,
                                     double measured_rf_az_deg, double measured_rf_el_deg);

void   wh_rf_grid_init(wh_rf_grid_t *grid, size_t w, size_t h,
                       double hfov_deg, double vfov_deg, float floor_dbm);
void   wh_rf_grid_cell_angle(const wh_rf_grid_t *grid, size_t gx, size_t gy,
                             double *out_az_deg, double *out_el_deg);
void   wh_rf_grid_stamp(wh_rf_grid_t *grid, double az_deg, double el_deg, float power_dbm);
float  wh_rf_grid_sample_bilinear(const wh_rf_grid_t *grid, double az_deg, double el_deg);
void   wh_rf_grid_deconvolve(wh_rf_grid_t *grid, float psf_sigma_cells, int iterations);
size_t wh_rf_grid_find_hotspots(const wh_rf_grid_t *grid, const wh_camera_config_t *cfg,
                                float min_above_floor_db, wh_hotspot_t *out, size_t max_out);

/* Overlay RF heatmap onto an RGB24 optical buffer (length = width * height * 3) */
void   wh_camera_composite_overlay(const wh_camera_config_t *cfg, const wh_rf_grid_t *grid,
                                   uint8_t *rgb_image, float min_display_db_above_floor,
                                   float max_alpha);

/* Map live boresight RF power (-95..-25 dBm) to Geiger audio frequency (220..2400 Hz) */
float  wh_geiger_freq_hz(float power_dbm, float floor_dbm);

/* Thermal/Inferno-like false color map for normalized intensity t in [0, 1] */
void   wh_colormap_thermal(float t, uint8_t *r, uint8_t *g, uint8_t *b);

#endif /* WIFI_HUNTER_CAMERA_H */
