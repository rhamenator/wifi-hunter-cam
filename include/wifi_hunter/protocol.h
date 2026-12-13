#ifndef WIFI_HUNTER_PROTOCOL_H
#define WIFI_HUNTER_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WH_PKT_MAGIC         0x57484331u /* "WHC1" */
#define WH_PKT_VERSION       1u
#define WH_MAX_CSI_BYTES     256u
#define WH_MAX_SUBCARRIERS   128u
#define WH_MAX_SSID_LEN      32u
#define WH_HEADER_WIRE_SIZE  69u

#define WH_FLAG_HAS_CSI      0x01u
#define WH_FLAG_HIDDEN_SSID  0x02u

typedef struct {
    uint8_t  node_id;
    uint8_t  channel;
    double   freq_mhz;
    int8_t   rssi_dbm;
    int8_t   noise_floor_dbm;
    uint8_t  frame_type;
    uint8_t  frame_subtype;
    uint8_t  flags;
    uint64_t timestamp_us;
    uint8_t  src_mac[6];
    uint8_t  bssid[6];
    char     ssid[WH_MAX_SSID_LEN + 1];
    uint16_t csi_len;
    int8_t   csi_iq[WH_MAX_CSI_BYTES];
} wh_wifi_obs_t;

typedef struct {
    double   freq_mhz;
    float    power_dbm;
    uint64_t timestamp_us;
} wh_spectrum_bin_t;

/* Portable wire encode/decode (no struct packing UB) */
size_t wh_encode_esp32_packet(const wh_wifi_obs_t *obs, uint8_t *out, size_t cap);
bool   wh_decode_esp32_packet(const uint8_t *buf, size_t len, wh_wifi_obs_t *out);

void   wh_format_mac(const uint8_t mac[6], char out[18]);
bool   wh_parse_mac(const char *str, uint8_t mac[6]);
double wh_wifi_channel_to_mhz(uint8_t channel);

#endif /* WIFI_HUNTER_PROTOCOL_H */
