/*
 * esp32-csi-rogue — ESP-IDF C Firmware for ESP32-S3 (N16R8)
 *
 * Extends the RuView / Action Lab Wi-Fi CSI architecture so each ESP32-S3 node
 * acts simultaneously as:
 *   1. A Wi-Fi Channel State Information (CSI) sensor (amplitude + phase per
 *      OFDM subcarrier for through-wall motion & multipath sensing).
 *   2. A passive 802.11 promiscuous rogue-signal sniffer emitting per-frame
 *      source MAC, BSSID, SSID (for beacons/probes), channel, RSSI, and CSI
 *      over UDP to the host C11 `wifi-hunter` sentinel / camera engine.
 *
 * Strictly passive receive-only (no packet injection, no deauth, no jamming).
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include "nvs_flash.h"

#ifndef WH_WIFI_SSID
#define WH_WIFI_SSID "YOUR_MANAGEMENT_AP_SSID"
#endif
#ifndef WH_WIFI_PASS
#define WH_WIFI_PASS "YOUR_MANAGEMENT_AP_PASS"
#endif
#ifndef WH_COLLECTOR_IP
#define WH_COLLECTOR_IP "192.168.1.100"
#endif
#ifndef WH_COLLECTOR_PORT
#define WH_COLLECTOR_PORT 5510
#endif
#ifndef WH_NODE_ID
#define WH_NODE_ID 1
#endif
#ifndef WH_LOCK_CHANNEL
#define WH_LOCK_CHANNEL 0
#endif
#ifndef WH_HOP_INTERVAL_MS
#define WH_HOP_INTERVAL_MS 250
#endif

static const char *TAG = "esp32_csi_rogue";

#define WH_PKT_MAGIC       0x57484331u
#define WH_PKT_VERSION     1u
#define WH_MAX_CSI_BYTES   256u
#define WH_MAX_SSID_LEN    32u

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t  version;
    uint8_t  node_id;
    uint8_t  channel;
    int8_t   rssi;
    int8_t   noise_floor;
    uint8_t  frame_type;
    uint8_t  frame_subtype;
    uint8_t  flags;
    uint64_t timestamp_us;
    uint8_t  src_mac[6];
    uint8_t  bssid[6];
    uint8_t  ssid_len;
    char     ssid[WH_MAX_SSID_LEN];
    uint16_t csi_len;
    int8_t   csi_iq[WH_MAX_CSI_BYTES];
} wh_esp32_packet_t;

static QueueHandle_t s_pkt_queue = NULL;
static volatile uint8_t s_current_channel = 1;
static volatile uint8_t s_lock_channel = WH_LOCK_CHANNEL;
static volatile uint8_t s_last_mac[6] = {0};
static volatile uint8_t s_last_bssid[6] = {0};
static volatile uint8_t s_last_ftype = 0;
static volatile uint8_t s_last_fsub = 0;

static void parse_80211_header(const uint8_t *buf, uint32_t len, wh_esp32_packet_t *out) {
    if (len < 24) {
        return;
    }
    uint16_t fc = (uint16_t)(buf[0] | ((uint16_t)buf[1] << 8));
    out->frame_type = (uint8_t)((fc >> 2) & 0x03u);
    out->frame_subtype = (uint8_t)((fc >> 4) & 0x0Fu);

    memcpy(out->src_mac, buf + 10, 6);
    memcpy(out->bssid, buf + 16, 6);

    if (out->frame_type == 0 && (out->frame_subtype == 8 || out->frame_subtype == 5)) {
        uint32_t ie_off = 24 + 12;
        if (ie_off + 2 <= len && buf[ie_off] == 0x00) {
            uint8_t slen = buf[ie_off + 1];
            if (slen == 0) {
                out->flags |= 0x02u;
            } else if (ie_off + 2 + slen <= len) {
                if (slen > WH_MAX_SSID_LEN) {
                    slen = WH_MAX_SSID_LEN;
                }
                bool all_zero = true;
                for (uint8_t i = 0; i < slen; ++i) {
                    if (buf[ie_off + 2 + i] != 0) {
                        all_zero = false;
                        break;
                    }
                }
                if (all_zero) {
                    out->flags |= 0x02u;
                } else {
                    memcpy(out->ssid, buf + ie_off + 2, slen);
                    out->ssid_len = slen;
                }
            }
        }
    }
}

static void IRAM_ATTR wifi_promiscuous_cb(void *buf, wifi_promiscuous_pkt_type_t type) {
    if (buf == NULL || s_pkt_queue == NULL) {
        return;
    }
    const wifi_promiscuous_pkt_t *ppkt = (const wifi_promiscuous_pkt_t *)buf;
    wh_esp32_packet_t pkt;
    memset(&pkt, 0, sizeof(pkt));

    pkt.magic = WH_PKT_MAGIC;
    pkt.version = WH_PKT_VERSION;
    pkt.node_id = WH_NODE_ID;
    pkt.channel = (uint8_t)ppkt->rx_ctrl.channel;
    pkt.rssi = (int8_t)ppkt->rx_ctrl.rssi;
    pkt.noise_floor = (int8_t)ppkt->rx_ctrl.noise_floor;
    pkt.timestamp_us = (uint64_t)esp_timer_get_time();

    parse_80211_header(ppkt->payload, ppkt->rx_ctrl.sig_len, &pkt);

    memcpy((void *)s_last_mac, pkt.src_mac, 6);
    memcpy((void *)s_last_bssid, pkt.bssid, 6);
    s_last_ftype = pkt.frame_type;
    s_last_fsub = pkt.frame_subtype;

    if (type == WIFI_PKT_MGMT || type == WIFI_PKT_DATA) {
        xQueueSendFromISR(s_pkt_queue, &pkt, NULL);
    }
}

static void IRAM_ATTR wifi_csi_cb(void *ctx, wifi_csi_info_t *info) {
    (void)ctx;
    if (info == NULL || info->buf == NULL || s_pkt_queue == NULL) {
        return;
    }
    wh_esp32_packet_t pkt;
    memset(&pkt, 0, sizeof(pkt));

    pkt.magic = WH_PKT_MAGIC;
    pkt.version = WH_PKT_VERSION;
    pkt.node_id = WH_NODE_ID;
    pkt.channel = (uint8_t)info->rx_ctrl.channel;
    pkt.rssi = (int8_t)info->rx_ctrl.rssi;
    pkt.noise_floor = (int8_t)info->rx_ctrl.noise_floor;
    pkt.frame_type = s_last_ftype;
    pkt.frame_subtype = s_last_fsub;
    pkt.flags = 0x01u;
    pkt.timestamp_us = (uint64_t)esp_timer_get_time();

    memcpy(pkt.src_mac, info->mac, 6);
    memcpy(pkt.bssid, (const void *)s_last_bssid, 6);

    uint16_t copy_len = (info->len > (int)WH_MAX_CSI_BYTES)
                            ? (uint16_t)WH_MAX_CSI_BYTES
                            : (uint16_t)info->len;
    pkt.csi_len = copy_len;
    memcpy(pkt.csi_iq, info->buf, copy_len);

    xQueueSendFromISR(s_pkt_queue, &pkt, NULL);
}

static void udp_sender_task(void *arg) {
    (void)arg;
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in dest;
    memset(&dest, 0, sizeof(dest));
    dest.sin_family = AF_INET;
    dest.sin_port = htons(WH_COLLECTOR_PORT);
    inet_pton(AF_INET, WH_COLLECTOR_IP, &dest.sin_addr);

    wh_esp32_packet_t pkt;
    for (;;) {
        if (xQueueReceive(s_pkt_queue, &pkt, pdMS_TO_TICKS(100)) == pdTRUE) {
            size_t send_len = offsetof(wh_esp32_packet_t, csi_iq) + pkt.csi_len;
            if (sock >= 0) {
                sendto(sock, &pkt, send_len, 0, (struct sockaddr *)&dest, sizeof(dest));
            }
        }
    }
}

static void channel_hop_task(void *arg) {
    (void)arg;
    for (;;) {
        if (s_lock_channel >= 1 && s_lock_channel <= 13) {
            if (s_current_channel != s_lock_channel) {
                s_current_channel = s_lock_channel;
                esp_wifi_set_channel(s_current_channel, WIFI_SECOND_CHAN_NONE);
            }
            vTaskDelay(pdMS_TO_TICKS(200));
        } else {
            s_current_channel = (uint8_t)((s_current_channel % 11) + 1);
            esp_wifi_set_channel(s_current_channel, WIFI_SECOND_CHAN_NONE);
            vTaskDelay(pdMS_TO_TICKS(WH_HOP_INTERVAL_MS));
        }
    }
}

void app_main(void) {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

    wifi_config_t sta_cfg;
    memset(&sta_cfg, 0, sizeof(sta_cfg));
    strncpy((char *)sta_cfg.sta.ssid, WH_WIFI_SSID, sizeof(sta_cfg.sta.ssid) - 1);
    strncpy((char *)sta_cfg.sta.password, WH_WIFI_PASS, sizeof(sta_cfg.sta.password) - 1);
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_cfg));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_connect());

    s_pkt_queue = xQueueCreate(64, sizeof(wh_esp32_packet_t));
    configASSERT(s_pkt_queue != NULL);

    wifi_csi_config_t csi_cfg = {
        .lltf_en = true,
        .htltf_en = true,
        .stbc_htltf2_en = true,
        .ltf_merge_en = true,
        .channel_filter_en = true,
        .manu_scale = false,
        .shift = false,
    };
    ESP_ERROR_CHECK(esp_wifi_set_csi_config(&csi_cfg));
    ESP_ERROR_CHECK(esp_wifi_set_csi_rx_cb(wifi_csi_cb, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_csi(true));

    wifi_promiscuous_filter_t filt = {
        .filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA
    };
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_filter(&filt));
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_rx_cb(wifi_promiscuous_cb));
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous(true));

    xTaskCreatePinnedToCore(udp_sender_task, "udp_sender", 4096, NULL, 5, NULL, 1);

    if (s_lock_channel != 0) {
        xTaskCreatePinnedToCore(channel_hop_task, "chan_hop", 2048, NULL, 3, NULL, 0);
    }

    ESP_LOGI(TAG, "Node %u online: streaming CSI + rogue MAC metadata to %s:%u",
             (unsigned)WH_NODE_ID, WH_COLLECTOR_IP, (unsigned)WH_COLLECTOR_PORT);
}
