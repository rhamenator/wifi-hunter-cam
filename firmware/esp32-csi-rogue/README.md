# ESP32-S3 CSI + Rogue Sniffer Firmware

Target hardware: **ESP32-S3-DevKitC-1 (N16R8)** (same board class shown in The Action Lab's video; choose a variant with an **IPEX/u.FL external antenna connector** if mounting it on the directional Wi-Fi camera head).

## Build & Flash (ESP-IDF v5.2+)

```bash
cd firmware/esp32-csi-rogue
idf.py set-target esp32s3
idf.py -DWH_NODE_ID=1 -DWH_COLLECTOR_IP="192.168.1.100" build
idf.py -p /dev/ttyACM0 flash monitor
```

## Notes
- Single 2.4 GHz radio: when associated with your management AP for UDP transport, the node stays on that AP's channel (ideal for RuView-style 3-node room CSI sensing).
- For dual-band 2.4/5 GHz Wi-Fi and inter-band non-Wi-Fi rogue hunting (300 MHz – 6 GHz), pair `wifi-hunter` with a Linux monitor-mode USB NIC (`MT7612U`/`MT7921AU`) and a TinySA Ultra or HackRF One (`hackrf_sweep`) on the directional LPDA camera head.
