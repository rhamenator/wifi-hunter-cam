#ifndef WIFI_HUNTER_RF_SOURCES_H
#define WIFI_HUNTER_RF_SOURCES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wifi_hunter/protocol.h"

#define WH_SIM_MAX_EMITTERS 16u

/*
 * Parse one CSV line from `hackrf_sweep` (8 GHz/s continuous 1..6000 MHz sweep):
 *   date, time, hz_low, hz_high, hz_bin_width, num_samples, dB0, dB1, ...
 * Returns number of spectrum bins populated into out_bins (up to max_bins).
 */
size_t wh_parse_hackrf_sweep_line(const char *line, wh_spectrum_bin_t *out_bins, size_t max_bins);

/*
 * Parse one line from TinySA Ultra serial sweep output ("freq_hz power_dbm" or "freq_mhz,power_dbm").
 */
bool   wh_parse_tinysa_line(const char *line, wh_spectrum_bin_t *out_bin);

/*
 * Parse one tab/comma-separated monitor-mode line from tshark/radiotap:
 *   src_mac,bssid,channel,rssi_dbm,frame_type,frame_subtype,ssid
 */
bool   wh_parse_monitor_csv_line(const char *line, wh_wifi_obs_t *out_obs);

/* Cross-platform UDP listener for ESP32-S3 CSI + promiscuous rogue packets */
typedef struct {
    intptr_t sock_fd;
    uint16_t port;
    bool     initialized;
} wh_udp_receiver_t;

bool wh_udp_receiver_open(wh_udp_receiver_t *rx, uint16_t port);
int  wh_udp_receiver_poll(wh_udp_receiver_t *rx, wh_wifi_obs_t *out_obs, uint32_t timeout_ms);
void wh_udp_receiver_close(wh_udp_receiver_t *rx);

/* ---------------- Physics-Based Multi-Band Room Simulator ---------------- */
typedef struct {
    char    name[48];
    double  az_deg;          /* True azimuth relative to camera center (-45..+45) */
    double  el_deg;          /* True elevation relative to camera center (-30..+30) */
    double  freq_mhz;        /* Operating frequency (supports Wi-Fi + all inter-band gaps) */
    float   tx_power_dbm;    /* Effective received boresight power at camera */
    bool    is_wifi;
    bool    is_rogue;
    bool    is_ghost_mirror; /* Multipath reflection ghost off metal appliance */
    uint8_t mac[6];
    char    ssid[WH_MAX_SSID_LEN + 1];
    uint8_t channel;
} wh_sim_emitter_t;

typedef struct {
    wh_sim_emitter_t emitters[WH_SIM_MAX_EMITTERS];
    size_t           emitter_count;
    double           antenna_aperture_cm; /* e.g., 22 cm wideband LPDA */
    float            noise_floor_dbm;
    uint32_t         rng_state;
} wh_rf_simulator_t;

void  wh_sim_init_default_room(wh_rf_simulator_t *sim);
float wh_sim_antenna_gain_db(double sep_deg, double beamwidth_deg);
float wh_sim_sample_direction_dbm(wh_rf_simulator_t *sim,
                                  double look_az_deg, double look_el_deg,
                                  double min_freq_mhz, double max_freq_mhz,
                                  bool rogue_only, const uint8_t *filter_mac);
void  wh_sim_generate_csi_packet(wh_rf_simulator_t *sim, const wh_sim_emitter_t *em,
                                 float motion_level, wh_wifi_obs_t *out_obs);

#endif /* WIFI_HUNTER_RF_SOURCES_H */
