# Hardware Bill of Materials (BOM)

Everything is grouped into modular phases so you can start with the exact ESP32-S3 CSI stack from The Action Lab video and expand into the **full 300 MHz – 6 GHz Wi-Fi + Inter-Band Optical-RF Camera**.

---

## Phase 1 — Video Stack + Multi-Node 2.4 GHz Rogue Sentinel (~$35–$55)

| Qty | Item | Exact Spec / Notes | Est. Cost |
| :---: | :--- | :--- | ---: |
| 3 | **ESP32-S3-DevKitC-1 (N16R8)** | 16 MB Flash / 8 MB Octal PSRAM. Buy **IPEX/u.FL antenna connector** variants (`ESP32-S3-WROOM-1U`) for at least one board so it can attach to a directional antenna. | $24–$36 |
| 3 | USB-C data cables + 5 V power | For flashing + stationary corner placement | $10–$15 |
| 1 | u.FL (IPEX) to SMA Female pigtail | 15 cm RG178 coax, for attaching a directional antenna to Node 1 | $4–$6 |

---

## Phase 2 — Convertible Optical + Wideband "Wi-Fi & RF Camera" (~$175–$360)

### Shared Sensor Head (Covers Wi-Fi 2.4/5 GHz AND All Inter-Band Non-Wi-Fi Gaps)

| Qty | Item | Exact Spec / Notes | Est. Cost |
| :---: | :--- | :--- | ---: |
| 1 | **Wideband Log-Periodic Dipole Array (LPDA)** | **400 MHz – 6 GHz** PCB or aluminum LPDA, SMA female. Single directional antenna covering 433/915 MHz, 1.2 GHz video, Cellular/DECT, 2.4 GHz Wi-Fi/BLE, 3.5 GHz gap, 5 GHz Wi-Fi, and 5.8 GHz FPV cams. | $20–$45 |
| 1 | *(Optional)* 14–16 dBi Dual-Band 2.4/5 GHz Patch Antenna | Tighter beamwidth when hunting Wi-Fi-only emitters; swap via SMA quick-disconnect. | $25–$40 |
| 1 | **Dual-Band Monitor-Mode USB Wi-Fi NIC** | Linux-supported external-antenna chipset: **Alfa AWUS036ACM (`MT7612U`)** or **`MT7921AU`** / **`RTL8812AU`** (RP-SMA jack). Captures 2.4 + 5 GHz MACs/BSSIDs/RSSI. | $35–$55 |
| 1 | **Wideband Inter-Band Receiver (pick one)** | **TinySA Ultra** (100 kHz – 5.3+ GHz, handheld, USB serial, ~$140) **OR** **HackRF One** (1 MHz – 6 GHz, `hackrf_sweep` @ 8 GHz/s, ~$150–$300). | $140–$300 |
| 1 | **Optical Camera** | 90°–110° wide-angle 1080p UVC USB webcam (or Raspberry Pi Camera Module 3 Wide), rigidly bolted parallel to LPDA boresight. | $25–$40 |
| 1 | **20 dB Inline SMA Attenuator** | Essential for close-range (<1 m) pinpointing when strong transmitters saturate RSSI. | $8–$12 |
| 1 | SMA / RP-SMA adapter & short RG316 jumper kit | Matches RP-SMA (Wi-Fi NIC) <-> SMA (LPDA / TinySA / HackRF). | $10–$15 |
| 1 | Copper foil tape + thin aluminum sheet (20×20 cm) | Grounded backplane behind sensor head to kill rear sidelobes. | $8–$12 |

### Mount Option 2A — Tripod Pan-Tilt RF Camera (+$40–$55)

| Qty | Item | Exact Spec / Notes | Est. Cost |
| :---: | :--- | :--- | ---: |
| 1 | 2-Axis Heavy-Duty Pan-Tilt Bracket | Aluminum camera gimbal bracket w/ standard 1/4"-20 tripod thread | $15–$20 |
| 2 | Metal-Gear High-Torque Servos | `DS3218` or `MG996R` (20 kg·cm handles LPDA + webcam smoothly) | $18–$25 |
| 1 | `PCA9685` 16-Ch I2C PWM Driver (or Arduino Nano) | Clean jitter-free servo stepping from RPi / USB serial | $7–$10 |

### Mount Option 2B — Handheld Walk-Around AR Sweeper (+$30–$45)

| Qty | Item | Exact Spec / Notes | Est. Cost |
| :---: | :--- | :--- | ---: |
| 1 | Camera Pistol Grip / Cold-Shoe Bar | Holds LPDA + webcam + receiver cleanly in one hand | $15–$20 |
| 1 | **BNO085 9-DOF IMU Breakout** | Hardware sensor-fused yaw/pitch quaternion over I2C/UART (very low drift) | $18–$25 |

---

## Phase 3 — Optional Upgrade: Electronic Phased-Array / AoA Camera ($450–$1,200+)

- **Coherent Multi-Channel SDR Path:** **KrakenSDR** (5 coherent RX channels) + 2.4/5 GHz downconverter front-end, or a coherent 4-channel SDR feeding a $\lambda/2$-spaced antenna array running MUSIC AoA.
- **Multi-Antenna Wi-Fi CSI Path:** Linux host + `PicoScenes` (`Intel AX210` / `QCA9300`) or `Nexmon CSI` with 3 phase-matched antennas spaced at $\lambda/2$ (~6.2 cm @ 2.4 GHz, ~2.8 cm @ 5 GHz) for joint AoA + Time-of-Flight multipath rejection.
