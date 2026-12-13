#include "wifi_hunter/rf_sources.h"
#include "wifi_hunter/bands.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

/* ---------------- Portable Little-Endian Serialization ---------------- */

static void write_u16_le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void write_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void write_u64_le(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        p[i] = (uint8_t)((v >> (8 * i)) & 0xFFu);
    }
}

static uint16_t read_u16_le(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint64_t read_u64_le(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) {
        v |= ((uint64_t)p[i] << (8 * i));
    }
    return v;
}

size_t wh_encode_esp32_packet(const wh_wifi_obs_t *obs, uint8_t *out, size_t cap) {
    if (obs == NULL || out == NULL) {
        return 0;
    }
    uint16_t csi_len = obs->csi_len > WH_MAX_CSI_BYTES ? (uint16_t)WH_MAX_CSI_BYTES : obs->csi_len;
    size_t needed = WH_HEADER_WIRE_SIZE + csi_len;
    if (cap < needed) {
        return 0;
    }

    memset(out, 0, needed);
    write_u32_le(out + 0, WH_PKT_MAGIC);
    out[4] = WH_PKT_VERSION;
    out[5] = obs->node_id;
    out[6] = obs->channel;
    out[7] = (uint8_t)obs->rssi_dbm;
    out[8] = (uint8_t)obs->noise_floor_dbm;
    out[9] = obs->frame_type;
    out[10] = obs->frame_subtype;
    out[11] = obs->flags;
    write_u64_le(out + 12, obs->timestamp_us);
    memcpy(out + 20, obs->src_mac, 6);
    memcpy(out + 26, obs->bssid, 6);

    size_t slen = strlen(obs->ssid);
    if (slen > WH_MAX_SSID_LEN) slen = WH_MAX_SSID_LEN;
    out[32] = (uint8_t)slen;
    memcpy(out + 33, obs->ssid, slen);

    write_u16_le(out + 65, csi_len);
    if (csi_len > 0) {
        memcpy(out + 67, obs->csi_iq, csi_len);
    }
    return 67u + csi_len;
}

bool wh_decode_esp32_packet(const uint8_t *buf, size_t len, wh_wifi_obs_t *out) {
    if (buf == NULL || out == NULL || len < 67u) {
        return false;
    }
    if (read_u32_le(buf + 0) != WH_PKT_MAGIC || buf[4] != WH_PKT_VERSION) {
        return false;
    }
    uint16_t csi_len = read_u16_le(buf + 65);
    if (csi_len > WH_MAX_CSI_BYTES || len < 67u + csi_len) {
        return false;
    }

    memset(out, 0, sizeof(*out));
    out->node_id = buf[5];
    out->channel = buf[6];
    out->freq_mhz = wh_wifi_channel_to_mhz(out->channel);
    out->rssi_dbm = (int8_t)buf[7];
    out->noise_floor_dbm = (int8_t)buf[8];
    out->frame_type = buf[9];
    out->frame_subtype = buf[10];
    out->flags = buf[11];
    out->timestamp_us = read_u64_le(buf + 12);
    memcpy(out->src_mac, buf + 20, 6);
    memcpy(out->bssid, buf + 26, 6);

    uint8_t slen = buf[32];
    if (slen > WH_MAX_SSID_LEN) slen = WH_MAX_SSID_LEN;
    memcpy(out->ssid, buf + 33, slen);
    out->ssid[slen] = '\0';

    out->csi_len = csi_len;
    if (csi_len > 0) {
        memcpy(out->csi_iq, buf + 67, csi_len);
    }
    return true;
}

void wh_format_mac(const uint8_t mac[6], char out[18]) {
    snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

bool wh_parse_mac(const char *str, uint8_t mac[6]) {
    if (str == NULL || mac == NULL) {
        return false;
    }
    unsigned int b[6] = {0};
    if (sscanf(str, "%2x:%2x:%2x:%2x:%2x:%2x",
               &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) {
        return false;
    }
    for (int i = 0; i < 6; ++i) {
        mac[i] = (uint8_t)b[i];
    }
    return true;
}

double wh_wifi_channel_to_mhz(uint8_t channel) {
    if (channel >= 1 && channel <= 13) {
        return 2407.0 + 5.0 * (double)channel;
    }
    if (channel == 14) {
        return 2484.0;
    }
    if (channel >= 36 && channel <= 177) {
        return 5000.0 + 5.0 * (double)channel;
    }
    return 0.0;
}

/* ---------------- Wideband & Monitor-Mode Parsers ---------------- */

size_t wh_parse_hackrf_sweep_line(const char *line, wh_spectrum_bin_t *out_bins, size_t max_bins) {
    if (line == NULL || out_bins == NULL || max_bins == 0) {
        return 0;
    }
    /* Format: YYYY-MM-DD, HH:MM:SS.us, hz_low, hz_high, hz_bin_width, num_samples, db0, db1, ... */
    char copy[4096];
    strncpy(copy, line, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';

    char *tok = strtok(copy, ",");
    int field = 0;
    double hz_low = 0.0;
    double hz_bin = 0.0;
    size_t count = 0;

    while (tok != NULL) {
        while (*tok && isspace((unsigned char)*tok)) tok++;
        if (field == 2) {
            hz_low = strtod(tok, NULL);
        } else if (field == 4) {
            hz_bin = strtod(tok, NULL);
        } else if (field >= 6 && count < max_bins) {
            char *endp = NULL;
            float dbm = strtof(tok, &endp);
            if (endp != tok && hz_bin > 0.0) {
                out_bins[count].freq_mhz = (hz_low + ((double)count + 0.5) * hz_bin) * 1e-6;
                out_bins[count].power_dbm = dbm;
                out_bins[count].timestamp_us = 0;
                count++;
            }
        }
        field++;
        tok = strtok(NULL, ",");
    }
    return count;
}

bool wh_parse_tinysa_line(const char *line, wh_spectrum_bin_t *out_bin) {
    if (line == NULL || out_bin == NULL) {
        return false;
    }
    double f = 0.0;
    float p = 0.0f;
    if (sscanf(line, " %lf , %f", &f, &p) != 2 &&
        sscanf(line, " %lf %f", &f, &p) != 2) {
        return false;
    }
    /* Auto-detect Hz vs MHz */
    if (f > 1e5) {
        f *= 1e-6;
    }
    out_bin->freq_mhz = f;
    out_bin->power_dbm = p;
    out_bin->timestamp_us = 0;
    return true;
}

bool wh_parse_monitor_csv_line(const char *line, wh_wifi_obs_t *out_obs) {
    if (line == NULL || out_obs == NULL) {
        return false;
    }
    char copy[512];
    strncpy(copy, line, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';
    size_t len = strlen(copy);
    while (len > 0 && (copy[len - 1] == '\n' || copy[len - 1] == '\r')) {
        copy[--len] = '\0';
    }

    char *parts[7] = {0};
    int n = 0;
    char *p = copy;
    parts[n++] = p;
    while (*p && n < 7) {
        if (*p == ',') {
            *p = '\0';
            parts[n++] = p + 1;
        }
        p++;
    }
    if (n < 6) {
        return false;
    }

    memset(out_obs, 0, sizeof(*out_obs));
    if (!wh_parse_mac(parts[0], out_obs->src_mac)) {
        return false;
    }
    if (!wh_parse_mac(parts[1], out_obs->bssid)) {
        memcpy(out_obs->bssid, out_obs->src_mac, 6);
    }
    out_obs->channel = (uint8_t)atoi(parts[2]);
    out_obs->freq_mhz = wh_wifi_channel_to_mhz(out_obs->channel);
    out_obs->rssi_dbm = (int8_t)atoi(parts[3]);
    out_obs->frame_type = (uint8_t)atoi(parts[4]);
    out_obs->frame_subtype = (uint8_t)atoi(parts[5]);
    out_obs->node_id = 1;
    if (n >= 7 && parts[6] != NULL) {
        if (strcmp(parts[6], "<hidden>") == 0) {
            out_obs->flags |= WH_FLAG_HIDDEN_SSID;
        } else {
            strncpy(out_obs->ssid, parts[6], WH_MAX_SSID_LEN);
        }
    }
    return true;
}

/* ---------------- Cross-Platform UDP Receiver ---------------- */

bool wh_udp_receiver_open(wh_udp_receiver_t *rx, uint16_t port) {
    if (rx == NULL) {
        return false;
    }
    memset(rx, 0, sizeof(*rx));
    rx->sock_fd = -1;
    rx->port = port;

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        return false;
    }
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
        WSACleanup();
        return false;
    }
#else
    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) {
        return false;
    }
#endif

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
#ifdef _WIN32
        closesocket(s);
        WSACleanup();
#else
        close(s);
#endif
        return false;
    }

    rx->sock_fd = (intptr_t)s;
    rx->initialized = true;
    return true;
}

int wh_udp_receiver_poll(wh_udp_receiver_t *rx, wh_wifi_obs_t *out_obs, uint32_t timeout_ms) {
    if (rx == NULL || !rx->initialized || out_obs == NULL) {
        return -1;
    }
    fd_set rfds;
    FD_ZERO(&rfds);
#ifdef _WIN32
    SOCKET s = (SOCKET)rx->sock_fd;
    FD_SET(s, &rfds);
    int nfds = 0;
#else
    int s = (int)rx->sock_fd;
    FD_SET(s, &rfds);
    int nfds = s + 1;
#endif
    struct timeval tv;
    tv.tv_sec = (long)(timeout_ms / 1000u);
    tv.tv_usec = (long)((timeout_ms % 1000u) * 1000u);

    int ready = select(nfds, &rfds, NULL, NULL, &tv);
    if (ready <= 0) {
        return ready;
    }

    uint8_t buf[512];
#ifdef _WIN32
    int got = recvfrom(s, (char *)buf, (int)sizeof(buf), 0, NULL, NULL);
#else
    ssize_t got = recvfrom(s, buf, sizeof(buf), 0, NULL, NULL);
#endif
    if (got <= 0) {
        return -1;
    }
    return wh_decode_esp32_packet(buf, (size_t)got, out_obs) ? 1 : 0;
}

void wh_udp_receiver_close(wh_udp_receiver_t *rx) {
    if (rx == NULL || !rx->initialized) {
        return;
    }
#ifdef _WIN32
    closesocket((SOCKET)rx->sock_fd);
    WSACleanup();
#else
    close((int)rx->sock_fd);
#endif
    rx->sock_fd = -1;
    rx->initialized = false;
}

/* ---------------- Physics-Based Multi-Band Room Simulator ---------------- */

static float sim_rand_gauss(uint32_t *state) {
    /* Deterministic xorshift32 -> Irwin-Hall approx normal N(0,1) */
    float sum = 0.0f;
    for (int i = 0; i < 6; ++i) {
        uint32_t x = *state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        *state = x;
        sum += (float)(x & 0xFFFFu) / 65535.0f;
    }
    return (sum - 3.0f) * 1.4142135f;
}

void wh_sim_init_default_room(wh_rf_simulator_t *sim) {
    if (sim == NULL) {
        return;
    }
    memset(sim, 0, sizeof(*sim));
    sim->antenna_aperture_cm = 22.0; /* 400 MHz - 6 GHz PCB LPDA */
    sim->noise_floor_dbm = -94.0f;
    sim->rng_state = 0xC0FFEE42u;

    /* 0: Legitimate allowlisted home Wi-Fi router (2.4 GHz, lower-left desk) */
    wh_sim_emitter_t *e = &sim->emitters[sim->emitter_count++];
    snprintf(e->name, sizeof(e->name), "Legit Home Router (2.4G)");
    e->az_deg = -30.0; e->el_deg = -14.0;
    e->freq_mhz = 2437.0; e->tx_power_dbm = -36.0f;
    e->is_wifi = true; e->is_rogue = false; e->channel = 6;
    wh_parse_mac("AA:BB:CC:10:20:30", e->mac);
    snprintf(e->ssid, sizeof(e->ssid), "HomeNet-Main");

    /* 1: Rogue Hidden Wi-Fi Spy Camera (2.4 GHz Ch 11, hidden SSID, bookshelf) */
    e = &sim->emitters[sim->emitter_count++];
    snprintf(e->name, sizeof(e->name), "ROGUE Hidden WiFi Cam (2.4G)");
    e->az_deg = -18.0; e->el_deg = 12.0;
    e->freq_mhz = 2462.0; e->tx_power_dbm = -38.0f;
    e->is_wifi = true; e->is_rogue = true; e->channel = 11;
    wh_parse_mac("DE:AD:BE:EF:01:02", e->mac);
    e->ssid[0] = '\0';

    /* 2: Multipath mirror ghost of Rogue #1 reflecting off metal refrigerator */
    e = &sim->emitters[sim->emitter_count++];
    snprintf(e->name, sizeof(e->name), "Multipath Reflection Ghost (Fridge)");
    e->az_deg = 32.0; e->el_deg = 4.0;
    e->freq_mhz = 2462.0; e->tx_power_dbm = -53.0f; /* 15 dB weaker than direct path */
    e->is_wifi = true; e->is_rogue = true; e->is_ghost_mirror = true; e->channel = 11;
    wh_parse_mac("DE:AD:BE:EF:01:02", e->mac);

    /* 3: Rogue 5 GHz Evil Twin AP (power strip near desk) */
    e = &sim->emitters[sim->emitter_count++];
    snprintf(e->name, sizeof(e->name), "ROGUE Evil Twin AP (5G)");
    e->az_deg = 14.0; e->el_deg = -16.0;
    e->freq_mhz = 5745.0; e->tx_power_dbm = -34.0f;
    e->is_wifi = true; e->is_rogue = true; e->channel = 149;
    wh_parse_mac("DE:AD:BE:EF:05:09", e->mac);
    snprintf(e->ssid, sizeof(e->ssid), "HomeNet-Main");

    /* 4: INTER-BAND NON-WIFI Rogue — 1.28 GHz covert analog video camera in ceiling vent */
    e = &sim->emitters[sim->emitter_count++];
    snprintf(e->name, sizeof(e->name), "INTER-BAND 1.28GHz Analog Cam");
    e->az_deg = 2.0; e->el_deg = 20.0;
    e->freq_mhz = 1280.0; e->tx_power_dbm = -41.0f;
    e->is_wifi = false; e->is_rogue = true;

    /* 5: INTER-BAND NON-WIFI Rogue — 433.92 MHz sub-GHz RF audio bug under desk */
    e = &sim->emitters[sim->emitter_count++];
    snprintf(e->name, sizeof(e->name), "INTER-BAND 433.92MHz Audio Bug");
    e->az_deg = 24.0; e->el_deg = -20.0;
    e->freq_mhz = 433.92; e->tx_power_dbm = -45.0f;
    e->is_wifi = false; e->is_rogue = true;

    /* 6: INTER-BAND NON-WIFI Rogue — 5.865 GHz FPV pinhole video link in smoke detector */
    e = &sim->emitters[sim->emitter_count++];
    snprintf(e->name, sizeof(e->name), "INTER-BAND 5.865GHz FPV Cam");
    e->az_deg = -4.0; e->el_deg = 24.0;
    e->freq_mhz = 5865.0; e->tx_power_dbm = -35.0f;
    e->is_wifi = false; e->is_rogue = true;
}

float wh_sim_antenna_gain_db(double sep_deg, double beamwidth_deg) {
    if (beamwidth_deg <= 1.0) {
        beamwidth_deg = 1.0;
    }
    /* Gaussian main-lobe approximation (-3 dB at sep = beamwidth/2), capped at -26 dB F/B */
    double half_bw = 0.5 * beamwidth_deg;
    double ratio = sep_deg / half_bw;
    double atten = -3.0 * ratio * ratio;
    if (atten < -26.0) {
        atten = -26.0;
    }
    return (float)atten;
}

float wh_sim_sample_direction_dbm(wh_rf_simulator_t *sim,
                                  double look_az_deg, double look_el_deg,
                                  double min_freq_mhz, double max_freq_mhz,
                                  bool rogue_only, const uint8_t *filter_mac) {
    if (sim == NULL) {
        return -100.0f;
    }

    double total_mw = pow(10.0, (double)sim->noise_floor_dbm / 10.0);

    for (size_t i = 0; i < sim->emitter_count; ++i) {
        const wh_sim_emitter_t *em = &sim->emitters[i];
        if (em->freq_mhz < min_freq_mhz || em->freq_mhz > max_freq_mhz) {
            continue;
        }
        if (rogue_only && !em->is_rogue) {
            continue;
        }
        if (filter_mac != NULL) {
            if (!em->is_wifi || memcmp(em->mac, filter_mac, 6) != 0) {
                continue;
            }
        }

        double daz = look_az_deg - em->az_deg;
        double del = look_el_deg - em->el_deg;
        double sep = sqrt(daz * daz + del * del);
        double bw = wh_approx_beamwidth_deg(em->freq_mhz, sim->antenna_aperture_cm);
        float rx_dbm = em->tx_power_dbm + wh_sim_antenna_gain_db(sep, bw);
        total_mw += pow(10.0, (double)rx_dbm / 10.0);
    }

    float power_dbm = (float)(10.0 * log10(total_mw)) + 0.6f * sim_rand_gauss(&sim->rng_state);
    return power_dbm;
}

void wh_sim_generate_csi_packet(wh_rf_simulator_t *sim, const wh_sim_emitter_t *em,
                                 float motion_level, wh_wifi_obs_t *out_obs) {
    if (sim == NULL || em == NULL || out_obs == NULL) {
        return;
    }
    memset(out_obs, 0, sizeof(*out_obs));
    out_obs->node_id = 1;
    out_obs->channel = em->channel ? em->channel : 6;
    out_obs->freq_mhz = em->freq_mhz;
    out_obs->rssi_dbm = (int8_t)em->tx_power_dbm;
    out_obs->noise_floor_dbm = -95;
    out_obs->frame_type = 0;
    out_obs->frame_subtype = 8;
    out_obs->flags = WH_FLAG_HAS_CSI;
    if (em->ssid[0] == '\0') {
        out_obs->flags |= WH_FLAG_HIDDEN_SSID;
    } else {
        strncpy(out_obs->ssid, em->ssid, WH_MAX_SSID_LEN);
    }
    memcpy(out_obs->src_mac, em->mac, 6);
    memcpy(out_obs->bssid, em->mac, 6);

    const size_t n_sc = 52;
    out_obs->csi_len = (uint16_t)(n_sc * 2);
    for (size_t k = 0; k < n_sc; ++k) {
        double base_amp = 42.0 + 4.0 * sin(0.25 * (double)k);
        double pert = (double)motion_level * 28.0 * sin(0.6 * (double)k + 1.1) +
                      (double)motion_level * 6.0 * (double)sim_rand_gauss(&sim->rng_state);
        double amp = base_amp + pert;
        if (amp < 4.0) amp = 4.0;
        if (amp > 110.0) amp = 110.0;
        double phase = 0.08 * (double)k + 0.35 * (double)motion_level * cos(0.3 * (double)k);
        int im = (int)llround(amp * sin(phase));
        int re = (int)llround(amp * cos(phase));
        if (im < -127) im = -127;
        if (im > 127) im = 127;
        if (re < -127) re = -127;
        if (re > 127) re = 127;
        out_obs->csi_iq[2 * k] = (int8_t)im;
        out_obs->csi_iq[2 * k + 1] = (int8_t)re;
    }
}
