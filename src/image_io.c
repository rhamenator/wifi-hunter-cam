#include "wifi_hunter/image_io.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------- Zero-Dependency Spec-Compliant PNG Writer ---------------- */

static uint32_t png_crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static void write_be32(FILE *fp, uint32_t v) {
    uint8_t b[4] = {
        (uint8_t)((v >> 24) & 0xFFu),
        (uint8_t)((v >> 16) & 0xFFu),
        (uint8_t)((v >> 8) & 0xFFu),
        (uint8_t)(v & 0xFFu)
    };
    fwrite(b, 1, 4, fp);
}

static bool write_png_chunk(FILE *fp, const char type[4], const uint8_t *data, uint32_t len) {
    write_be32(fp, len);
    uint8_t *crc_buf = (uint8_t *)malloc(4u + (size_t)len);
    if (crc_buf == NULL) return false;
    memcpy(crc_buf, type, 4);
    if (len > 0 && data != NULL) {
        memcpy(crc_buf + 4, data, len);
    }
    fwrite(crc_buf, 1, 4u + (size_t)len, fp);
    uint32_t crc = png_crc32(crc_buf, 4u + (size_t)len);
    write_be32(fp, crc);
    free(crc_buf);
    return true;
}

bool wh_write_png_rgb(const char *path, const uint8_t *rgb, int width, int height) {
    if (path == NULL || rgb == NULL || width <= 0 || height <= 0) {
        return false;
    }
    FILE *fp = fopen(path, "wb");
    if (fp == NULL) {
        return false;
    }

    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    fwrite(sig, 1, 8, fp);

    /* IHDR: RGB 8-bit */
    uint8_t ihdr[13];
    ihdr[0] = (uint8_t)((width >> 24) & 0xFF);
    ihdr[1] = (uint8_t)((width >> 16) & 0xFF);
    ihdr[2] = (uint8_t)((width >> 8) & 0xFF);
    ihdr[3] = (uint8_t)(width & 0xFF);
    ihdr[4] = (uint8_t)((height >> 24) & 0xFF);
    ihdr[5] = (uint8_t)((height >> 16) & 0xFF);
    ihdr[6] = (uint8_t)((height >> 8) & 0xFF);
    ihdr[7] = (uint8_t)(height & 0xFF);
    ihdr[8] = 8; /* bit depth */
    ihdr[9] = 2; /* truecolor RGB */
    ihdr[10] = 0;
    ihdr[11] = 0;
    ihdr[12] = 0;
    if (!write_png_chunk(fp, "IHDR", ihdr, 13)) {
        fclose(fp);
        return false;
    }

    /* Raw filtered scanlines: 1 filter byte (0=None) + width*3 RGB bytes per row */
    size_t row_bytes = 1u + (size_t)width * 3u;
    size_t raw_len = row_bytes * (size_t)height;
    uint8_t *raw = (uint8_t *)malloc(raw_len);
    if (raw == NULL) {
        fclose(fp);
        return false;
    }

    uint32_t s1 = 1u, s2 = 0u;
    for (int y = 0; y < height; ++y) {
        uint8_t *dst = raw + (size_t)y * row_bytes;
        dst[0] = 0; /* Filter None */
        memcpy(dst + 1, rgb + (size_t)y * (size_t)width * 3u, (size_t)width * 3u);
        for (size_t i = 0; i < row_bytes; ++i) {
            s1 = (s1 + dst[i]) % 65521u;
            s2 = (s2 + s1) % 65521u;
        }
    }
    uint32_t adler = (s2 << 16) | s1;

    /* Wrap raw bytes in zlib header + RFC1951 stored DEFLATE blocks (max 65535 bytes/block) */
    size_t max_blk = 65535u;
    size_t num_blks = (raw_len + max_blk - 1u) / max_blk;
    size_t zlen = 2u + raw_len + num_blks * 5u + 4u;
    uint8_t *zbuf = (uint8_t *)malloc(zlen);
    if (zbuf == NULL) {
        free(raw);
        fclose(fp);
        return false;
    }

    size_t pos = 0;
    zbuf[pos++] = 0x78; /* CMF: deflate, 32K window */
    zbuf[pos++] = 0x01; /* FLG: no preset dict, check bits valid (0x7801 % 31 == 0) */

    size_t off = 0;
    while (off < raw_len) {
        size_t chunk = raw_len - off;
        if (chunk > max_blk) chunk = max_blk;
        uint8_t bfinal = (off + chunk >= raw_len) ? 1u : 0u;
        uint16_t clen = (uint16_t)chunk;
        uint16_t nlen = (uint16_t)(~clen);
        zbuf[pos++] = bfinal;
        zbuf[pos++] = (uint8_t)(clen & 0xFFu);
        zbuf[pos++] = (uint8_t)((clen >> 8) & 0xFFu);
        zbuf[pos++] = (uint8_t)(nlen & 0xFFu);
        zbuf[pos++] = (uint8_t)((nlen >> 8) & 0xFFu);
        memcpy(zbuf + pos, raw + off, chunk);
        pos += chunk;
        off += chunk;
    }

    zbuf[pos++] = (uint8_t)((adler >> 24) & 0xFFu);
    zbuf[pos++] = (uint8_t)((adler >> 16) & 0xFFu);
    zbuf[pos++] = (uint8_t)((adler >> 8) & 0xFFu);
    zbuf[pos++] = (uint8_t)(adler & 0xFFu);

    bool ok = write_png_chunk(fp, "IDAT", zbuf, (uint32_t)pos);
    if (ok) {
        ok = write_png_chunk(fp, "IEND", NULL, 0);
    }

    free(zbuf);
    free(raw);
    fclose(fp);
    return ok;
}

/* ---------------- Drawing Primitives & Compact 5x7 Font ---------------- */

void wh_draw_pixel(uint8_t *rgb, int w, int h, int x, int y,
                   uint8_t r, uint8_t g, uint8_t b, float alpha) {
    if (rgb == NULL || x < 0 || y < 0 || x >= w || y >= h) return;
    size_t idx = ((size_t)y * (size_t)w + (size_t)x) * 3u;
    if (alpha >= 0.999f) {
        rgb[idx + 0] = r;
        rgb[idx + 1] = g;
        rgb[idx + 2] = b;
    } else if (alpha > 0.0f) {
        rgb[idx + 0] = (uint8_t)((1.0f - alpha) * rgb[idx + 0] + alpha * r);
        rgb[idx + 1] = (uint8_t)((1.0f - alpha) * rgb[idx + 1] + alpha * g);
        rgb[idx + 2] = (uint8_t)((1.0f - alpha) * rgb[idx + 2] + alpha * b);
    }
}

void wh_draw_rect_filled(uint8_t *rgb, int w, int h, int x, int y, int rw, int rh,
                         uint8_t r, uint8_t g, uint8_t b, float alpha) {
    for (int yy = y; yy < y + rh; ++yy) {
        for (int xx = x; xx < x + rw; ++xx) {
            wh_draw_pixel(rgb, w, h, xx, yy, r, g, b, alpha);
        }
    }
}

void wh_draw_rect_outline(uint8_t *rgb, int w, int h, int x, int y, int rw, int rh,
                          uint8_t r, uint8_t g, uint8_t b) {
    wh_draw_line(rgb, w, h, x, y, x + rw - 1, y, r, g, b);
    wh_draw_line(rgb, w, h, x, y + rh - 1, x + rw - 1, y + rh - 1, r, g, b);
    wh_draw_line(rgb, w, h, x, y, x, y + rh - 1, r, g, b);
    wh_draw_line(rgb, w, h, x + rw - 1, y, x + rw - 1, y + rh - 1, r, g, b);
}

void wh_draw_line(uint8_t *rgb, int w, int h, int x0, int y0, int x1, int y1,
                  uint8_t r, uint8_t g, uint8_t b) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        wh_draw_pixel(rgb, w, h, x0, y0, r, g, b, 1.0f);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void wh_draw_crosshair(uint8_t *rgb, int w, int h, int cx, int cy, int radius,
                       uint8_t r, uint8_t g, uint8_t b) {
    wh_draw_line(rgb, w, h, cx - radius, cy, cx - 4, cy, r, g, b);
    wh_draw_line(rgb, w, h, cx + 4, cy, cx + radius, cy, r, g, b);
    wh_draw_line(rgb, w, h, cx, cy - radius, cx, cy - 4, r, g, b);
    wh_draw_line(rgb, w, h, cx, cy + 4, cx, cy + radius, r, g, b);
    wh_draw_rect_outline(rgb, w, h, cx - radius / 2, cy - radius / 2, radius, radius, r, g, b);
}

/* Minimal uppercase/digit/punctuation 5x7 bitmap glyphs */
static void get_glyph_5x7(char c, uint8_t rows[7]) {
    memset(rows, 0, 7);
    c = (char)toupper((unsigned char)c);
    switch (c) {
        case 'A': { uint8_t g[7]={0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}; memcpy(rows,g,7); break; }
        case 'B': { uint8_t g[7]={0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}; memcpy(rows,g,7); break; }
        case 'C': { uint8_t g[7]={0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}; memcpy(rows,g,7); break; }
        case 'D': { uint8_t g[7]={0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}; memcpy(rows,g,7); break; }
        case 'E': { uint8_t g[7]={0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}; memcpy(rows,g,7); break; }
        case 'F': { uint8_t g[7]={0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}; memcpy(rows,g,7); break; }
        case 'G': { uint8_t g[7]={0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}; memcpy(rows,g,7); break; }
        case 'H': { uint8_t g[7]={0x11,0x11,0x11,0x1F,0x11,0x11,0x11}; memcpy(rows,g,7); break; }
        case 'I': { uint8_t g[7]={0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}; memcpy(rows,g,7); break; }
        case 'J': { uint8_t g[7]={0x07,0x02,0x02,0x02,0x12,0x12,0x0C}; memcpy(rows,g,7); break; }
        case 'K': { uint8_t g[7]={0x11,0x12,0x14,0x18,0x14,0x12,0x11}; memcpy(rows,g,7); break; }
        case 'L': { uint8_t g[7]={0x10,0x10,0x10,0x10,0x10,0x10,0x1F}; memcpy(rows,g,7); break; }
        case 'M': { uint8_t g[7]={0x11,0x1B,0x15,0x15,0x11,0x11,0x11}; memcpy(rows,g,7); break; }
        case 'N': { uint8_t g[7]={0x11,0x19,0x15,0x13,0x11,0x11,0x11}; memcpy(rows,g,7); break; }
        case 'O': { uint8_t g[7]={0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}; memcpy(rows,g,7); break; }
        case 'P': { uint8_t g[7]={0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}; memcpy(rows,g,7); break; }
        case 'Q': { uint8_t g[7]={0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}; memcpy(rows,g,7); break; }
        case 'R': { uint8_t g[7]={0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}; memcpy(rows,g,7); break; }
        case 'S': { uint8_t g[7]={0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}; memcpy(rows,g,7); break; }
        case 'T': { uint8_t g[7]={0x1F,0x04,0x04,0x04,0x04,0x04,0x04}; memcpy(rows,g,7); break; }
        case 'U': { uint8_t g[7]={0x11,0x11,0x11,0x11,0x11,0x11,0x0E}; memcpy(rows,g,7); break; }
        case 'V': { uint8_t g[7]={0x11,0x11,0x11,0x11,0x11,0x0A,0x04}; memcpy(rows,g,7); break; }
        case 'W': { uint8_t g[7]={0x11,0x11,0x11,0x15,0x15,0x1B,0x11}; memcpy(rows,g,7); break; }
        case 'X': { uint8_t g[7]={0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}; memcpy(rows,g,7); break; }
        case 'Y': { uint8_t g[7]={0x11,0x11,0x0A,0x04,0x04,0x04,0x04}; memcpy(rows,g,7); break; }
        case 'Z': { uint8_t g[7]={0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}; memcpy(rows,g,7); break; }
        case '0': { uint8_t g[7]={0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}; memcpy(rows,g,7); break; }
        case '1': { uint8_t g[7]={0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}; memcpy(rows,g,7); break; }
        case '2': { uint8_t g[7]={0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}; memcpy(rows,g,7); break; }
        case '3': { uint8_t g[7]={0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E}; memcpy(rows,g,7); break; }
        case '4': { uint8_t g[7]={0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}; memcpy(rows,g,7); break; }
        case '5': { uint8_t g[7]={0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}; memcpy(rows,g,7); break; }
        case '6': { uint8_t g[7]={0x0E,0x10,0x10,0x1E,0x11,0x11,0x0E}; memcpy(rows,g,7); break; }
        case '7': { uint8_t g[7]={0x1F,0x01,0x02,0x04,0x08,0x08,0x08}; memcpy(rows,g,7); break; }
        case '8': { uint8_t g[7]={0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}; memcpy(rows,g,7); break; }
        case '9': { uint8_t g[7]={0x0E,0x11,0x11,0x0F,0x01,0x01,0x0E}; memcpy(rows,g,7); break; }
        case '-': { uint8_t g[7]={0x00,0x00,0x00,0x1F,0x00,0x00,0x00}; memcpy(rows,g,7); break; }
        case '+': { uint8_t g[7]={0x00,0x04,0x04,0x1F,0x04,0x04,0x00}; memcpy(rows,g,7); break; }
        case '.': { uint8_t g[7]={0x00,0x00,0x00,0x00,0x00,0x06,0x06}; memcpy(rows,g,7); break; }
        case ',': { uint8_t g[7]={0x00,0x00,0x00,0x00,0x06,0x06,0x0C}; memcpy(rows,g,7); break; }
        case ':': { uint8_t g[7]={0x00,0x06,0x06,0x00,0x06,0x06,0x00}; memcpy(rows,g,7); break; }
        case '/': { uint8_t g[7]={0x01,0x01,0x02,0x04,0x08,0x10,0x10}; memcpy(rows,g,7); break; }
        case '(': { uint8_t g[7]={0x02,0x04,0x08,0x08,0x08,0x04,0x02}; memcpy(rows,g,7); break; }
        case ')': { uint8_t g[7]={0x08,0x04,0x02,0x02,0x02,0x04,0x08}; memcpy(rows,g,7); break; }
        case '#': { uint8_t g[7]={0x0A,0x1F,0x0A,0x0A,0x1F,0x0A,0x00}; memcpy(rows,g,7); break; }
        case '|': { uint8_t g[7]={0x04,0x04,0x04,0x04,0x04,0x04,0x04}; memcpy(rows,g,7); break; }
        default: break;
    }
}

void wh_draw_text(uint8_t *rgb, int w, int h, int x, int y, int scale,
                  uint8_t r, uint8_t g, uint8_t b, const char *text) {
    if (rgb == NULL || text == NULL || scale < 1) return;
    int cx = x;
    for (const char *p = text; *p != '\0'; ++p) {
        uint8_t rows[7];
        get_glyph_5x7(*p, rows);
        for (int row = 0; row < 7; ++row) {
            for (int col = 0; col < 5; ++col) {
                if ((rows[row] & (1u << (4 - col))) != 0u) {
                    wh_draw_rect_filled(rgb, w, h, cx + col * scale, y + row * scale,
                                        scale, scale, r, g, b, 1.0f);
                }
            }
        }
        cx += 6 * scale;
    }
}

void wh_render_demo_optical_room(uint8_t *rgb, int w, int h, const wh_camera_config_t *cfg) {
    if (rgb == NULL || cfg == NULL) return;

    /* Subtle dark-slate room walls + ceiling + floor perspective */
    for (int y = 0; y < h; ++y) {
        uint8_t wall_r = 42, wall_g = 48, wall_b = 58;
        if (y < h / 5) {
            wall_r = 58; wall_g = 62; wall_b = 70; /* ceiling */
        } else if (y > (h * 3) / 4) {
            wall_r = 34; wall_g = 30; wall_b = 28; /* floor */
        }
        for (int x = 0; x < w; ++x) {
            size_t idx = ((size_t)y * (size_t)w + (size_t)x) * 3u;
            rgb[idx + 0] = wall_r;
            rgb[idx + 1] = wall_g;
            rgb[idx + 2] = wall_b;
        }
    }

    /* Ceiling / wall / floor horizon lines */
    wh_draw_line(rgb, w, h, 0, h / 5, w - 1, h / 5, 85, 92, 105);
    wh_draw_line(rgb, w, h, 0, (h * 3) / 4, w - 1, (h * 3) / 4, 85, 92, 105);

    /* Draw room landmarks aligned to wh_sim_init_default_room() coordinates */
    int u = 0, v = 0;

    /* Bookshelf at (-18, +12) */
    if (wh_camera_project(cfg, -18.0, 12.0, &u, &v)) {
        wh_draw_rect_filled(rgb, w, h, u - 55, v - 35, 110, 120, 62, 48, 38, 1.0f);
        wh_draw_rect_outline(rgb, w, h, u - 55, v - 35, 110, 120, 110, 88, 70);
        wh_draw_line(rgb, w, h, u - 55, v, u + 55, v, 110, 88, 70);
        wh_draw_line(rgb, w, h, u - 55, v + 40, u + 55, v + 40, 110, 88, 70);
        wh_draw_text(rgb, w, h, u - 48, v - 48, 1, 180, 195, 210, "BOOKSHELF");
    }

    /* Legit router on lower-left stand (-30, -14) */
    if (wh_camera_project(cfg, -30.0, -14.0, &u, &v)) {
        wh_draw_rect_filled(rgb, w, h, u - 26, v - 8, 52, 18, 30, 35, 42, 1.0f);
        wh_draw_rect_outline(rgb, w, h, u - 26, v - 8, 52, 18, 120, 200, 140);
        wh_draw_line(rgb, w, h, u - 16, v - 8, u - 16, v - 26, 120, 200, 140);
        wh_draw_line(rgb, w, h, u + 16, v - 8, u + 16, v - 26, 120, 200, 140);
        wh_draw_text(rgb, w, h, u - 34, v + 16, 1, 150, 220, 165, "HOME ROUTER");
    }

    /* Ceiling HVAC vent (+2, +20) & smoke detector (-4, +24) */
    if (wh_camera_project(cfg, 2.0, 20.0, &u, &v)) {
        wh_draw_rect_filled(rgb, w, h, u - 30, v - 12, 60, 24, 90, 96, 104, 1.0f);
        wh_draw_rect_outline(rgb, w, h, u - 30, v - 12, 60, 24, 150, 160, 175);
        wh_draw_text(rgb, w, h, u + 36, v - 4, 1, 180, 195, 210, "HVAC VENT");
    }
    if (wh_camera_project(cfg, -4.0, 24.0, &u, &v)) {
        wh_draw_rect_filled(rgb, w, h, u - 14, v - 8, 28, 14, 170, 175, 180, 1.0f);
        wh_draw_text(rgb, w, h, u - 82, v - 6, 1, 180, 195, 210, "SMOKE DET");
    }

    /* Desk & power strip (+14, -16) + under-desk cavity (+24, -20) */
    if (wh_camera_project(cfg, 18.0, -14.0, &u, &v)) {
        wh_draw_rect_filled(rgb, w, h, u - 85, v - 10, 170, 14, 78, 60, 44, 1.0f);
        wh_draw_rect_outline(rgb, w, h, u - 85, v - 10, 170, 14, 125, 100, 76);
        wh_draw_line(rgb, w, h, u - 75, v + 4, u - 75, v + 75, 125, 100, 76);
        wh_draw_line(rgb, w, h, u + 75, v + 4, u + 75, v + 75, 125, 100, 76);
        wh_draw_text(rgb, w, h, u - 20, v - 24, 1, 180, 195, 210, "DESK");
    }

    /* Metal Refrigerator on right (+32, +4) — multipath reflector */
    if (wh_camera_project(cfg, 32.0, 4.0, &u, &v)) {
        wh_draw_rect_filled(rgb, w, h, u - 42, v - 95, 84, 190, 105, 115, 128, 1.0f);
        wh_draw_rect_outline(rgb, w, h, u - 42, v - 95, 84, 190, 170, 182, 198);
        wh_draw_line(rgb, w, h, u - 42, v - 20, u + 42, v - 20, 170, 182, 198);
        wh_draw_text(rgb, w, h, u - 40, v - 108, 1, 195, 210, 225, "METAL FRIDGE");
    }
}
