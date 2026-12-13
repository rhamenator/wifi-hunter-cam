#ifndef WIFI_HUNTER_IMAGE_IO_H
#define WIFI_HUNTER_IMAGE_IO_H

#include <stdbool.h>
#include <stdint.h>

#include "wifi_hunter/camera.h"

/* Pure C11 spec-compliant PNG writer (RGB24, zero external libraries) */
bool wh_write_png_rgb(const char *path, const uint8_t *rgb, int width, int height);

/* Simple optical drawing primitives for HUD, reticles, and schematic room background */
void wh_draw_pixel(uint8_t *rgb, int w, int h, int x, int y, uint8_t r, uint8_t g, uint8_t b, float alpha);
void wh_draw_rect_filled(uint8_t *rgb, int w, int h, int x, int y, int rw, int rh,
                         uint8_t r, uint8_t g, uint8_t b, float alpha);
void wh_draw_rect_outline(uint8_t *rgb, int w, int h, int x, int y, int rw, int rh,
                          uint8_t r, uint8_t g, uint8_t b);
void wh_draw_line(uint8_t *rgb, int w, int h, int x0, int y0, int x1, int y1,
                  uint8_t r, uint8_t g, uint8_t b);
void wh_draw_crosshair(uint8_t *rgb, int w, int h, int cx, int cy, int radius,
                       uint8_t r, uint8_t g, uint8_t b);
void wh_draw_text(uint8_t *rgb, int w, int h, int x, int y, int scale,
                  uint8_t r, uint8_t g, uint8_t b, const char *text);

/* Render a clean schematic optical room scene aligned to wh_sim_init_default_room() */
void wh_render_demo_optical_room(uint8_t *rgb, int w, int h, const wh_camera_config_t *cfg);

#endif /* WIFI_HUNTER_IMAGE_IO_H */
