# Wi-Fi Signal Visualizer & Rogue-Signal "Camera" — Build Plan

> **Source Video Analyzed:** *Seeing Through Walls Using Nothing but Wi-Fi* — **The Action Lab** (Dec 12, 2026)  
> **Video URL:** https://www.youtube.com/watch?v=R8VM2NlWVZQ  
> **Reference Projects from Video:** [ruvnet/RuView](https://github.com/ruvnet/RuView) (ESP32-S3 CSI firmware + Rust aggregator) & [tmanish/raven-scope](https://github.com/tmanish/raven-scope) (RSSI/CSI visualizer)

---

## 1. Reality Check: What the Video Actually Built vs. Hunting Rogue Signals

The video blends **two fundamentally different RF capabilities**. Separating them upfront keeps the build grounded in real physics and avoids buying hardware that cannot do what you need:

| Capability | Shown in Video | Real-World Physics | Useful for Hunting Rogue Signals? |
| :--- | :--- | :--- | :--- |
| **1. Passive CSI Sensing** *(Chapters 5–8)* | **Real hardware demo:** 3× `ESP32-S3 (N16R8)` boards running `RuView` CSI firmware + modified `RavenScope`. | Measures OFDM subcarrier amplitude & phase distortion caused by multipath echoes. Detects *motion/disturbances* in the room and behind walls. | **Partially.** Great for always-on monitoring, anomaly detection, and per-MAC signal fingerprinting on 2.4 GHz—but omnidirectional ESP32s alone do **not** produce a directional "camera" image of where an emitter is sitting. |
| **2. "Microwave Vision" Camera** *(Chapter 4)* | **CGI simulation** showing routers, phones, and cell towers glowing in a translucent room with ~5–12 cm blur. | **Radio Direction Finding (RDF) / RF Imaging:** measures RF power (and optionally phase/AoA) as a function of azimuth & elevation angle, then overlays a heatmap onto an optical camera feed. | **Yes — this is the core tool you need.** Combined with packet/MAC filtering, you can make *only* a specific rogue BSSID, hidden camera, or unauthorized emitter "glow" on screen so you can walk straight to it. |

### The Physics Constraint (Resolution & Wavelength)
Wi-Fi wavelengths are large compared to visible light:
- **2.4 GHz:** $\lambda \approx 12.5\text{ cm}$ (~5 inches)
- **5 GHz:** $\lambda \approx 5.2\text{–}6.0\text{ cm}$ (~2.2 inches)

Angular resolution of any RF camera is bounded by aperture size $D$ ($\theta \approx \lambda / D$). A handheld directional antenna (~15–25 cm across) produces a beamwidth of roughly **25°–45°**—blurry on its own, just like Chapter 4 of the video explains. **Overlapping that blurred RF heatmap onto a crisp optical camera view** (plus moving/sweeping from two angles) gives you immediate visual targeting down to a specific shelf, wall cavity, outlet, or ceiling tile.

> [!IMPORTANT]
> **ESP32-S3 Band Blind Spot & Inter-Band Non-Wi-Fi Rogue Sources:** The `ESP32-S3` boards used in the video are **2.4 GHz Wi-Fi only**. Real-world rogue transmitters frequently hide either on **5 GHz Wi-Fi** or **in the spectrum gaps between Wi-Fi bands** (315/433/915 MHz ISM bugs & LoRa trackers, 700–2170 MHz cellular/DECT bugs, 1.2 GHz analog hidden cameras, 1.575 GHz GPS jammers, 2.4 GHz BLE/AirTags/Zigbee/FHSS spy cams, 2.5–5.1 GHz telemetry/UWB, and 5.8 GHz analog/FPV hidden video links). This plan uses a **wideband Log-Periodic Dipole Array (LPDA, 400 MHz–6 GHz)** paired with pluggable **Wi-Fi (Monitor NIC + ESP32-S3 CSI)** and **Wideband Spectrum (TinySA Ultra / `hackrf_sweep`)** receivers on the same optical camera head so you can image *both* Wi-Fi and every inter-band non-Wi-Fi source.

### Covered Spectrum Map (Wi-Fi + Inter-Band Gaps)

| Band / Gap | Frequency Range | Common Rogue / Non-Wi-Fi Sources | Primary Sensor |
| :--- | :--- | :--- | :--- |
| **Sub-GHz ISM** | 300 – 960 MHz | 315/433/868/915 MHz RF bugs, LoRa trackers, wireless mics, garage/keyfob jammers | TinySA Ultra / HackRF + LPDA |
| **Cellular / DECT / GPS Gap** | 700 – 2170 MHz | Hidden SIM/LTE/GSM audio bugs, 1.2 GHz analog hidden cameras, 1.575 GHz GPS jammers, 1.9 GHz DECT | TinySA Ultra / HackRF + LPDA |
| **2.4 GHz ISM + Wi-Fi** | 2400 – 2500 MHz | Rogue APs, Evil Twins, ESP32/IoT implants, BLE/AirTags, Zigbee, proprietary 2.4 GHz FHSS cams | ESP32-S3 CSI + Dual-Band Monitor NIC + BLE + Wideband |
| **Mid-Band Inter-Wi-Fi Gap** | 2500 – 5150 MHz | 2.6/3.5 GHz cellular/CBRS relays, 3.1–4.8 GHz UWB trackers, proprietary telemetry/radars | TinySA Ultra / HackRF + LPDA |
| **5 GHz Wi-Fi (UNII 1–3)** | 5150 – 5850 MHz | Dual-band rogue APs, 5 GHz hidden IP cameras, unauthorized mesh bridges | Dual-Band Monitor NIC + Wideband |
| **5.8 GHz Analog / FPV Video** | 5645 – 5945 MHz | Analog 5.8 GHz hidden video transmitters, covert drone/FPV video links | TinySA Ultra / HackRF + LPDA |
| **6 GHz Wi-Fi 6E/7** | 5925 – 7125 MHz | Next-gen rogue 6 GHz APs (requires 6E monitor NIC / wideband front-end) | 6E Monitor NIC / Wideband SDR |

---

## 2. Target System Architecture

The cleanest practical design pairs **two layers**:
1. **Sentinel Grid (Video Stack, Adapted):** Stationary nodes that continuously watch the RF environment, maintain an allowlist of known devices, alert on rogue emitters, and lock onto the rogue's MAC/BSSID and channel.
2. **Wi-Fi Camera Rig (Optical + Directional RF Overlay):** A portable/tripod unit you aim at the target zone to visually paint the emitter's location onto live video.

```mermaid
flowchart LR
    subgraph L1["Layer 1: Sentinel Grid (Video Stack Extended)"]
        ESP["3x ESP32-S3 N16R8\n(RuView CSI + Promiscuous Sniffer)"]
        NIC["Dual-Band Monitor NIC\n(2.4 + 5 GHz Linux Host / RPi)"]
        ESP -->|UDP CSI + Frame Meta| REG["Rogue Detector &\nAllowlist Registry"]
        NIC -->|802.11 Mgmt/Data Frames| REG
        REG --> ALERT["Target Selector\n(Filter by Rogue MAC / Channel)"]
    end

    subgraph L2["Layer 2: Optical + RF 'Wi-Fi Camera'"]
        ANT["Directional Antenna\n(2.4/5 GHz Patch or Yagi\n+ Shielded Backplane)"]
        RX["RF Receiver\n(Dual-Band Monitor NIC,\nESP32-S3 u.FL, or TinySA/SDR)"]
        CAM["Optical Camera\n(USB / RPi Cam)"]
        POSE["Angle Tracker\n(Pan-Tilt Servos OR\n9-DOF IMU + Optical Flow)"]

        ANT --> RX
        RX -->|Per-MAC RSSI & CSI| FUSE["RF-Optical Fusion Engine\n(Python + OpenCV)"]
        CAM -->|Live Video Frame| FUSE
        POSE -->|Azimuth, Elevation| FUSE
        ALERT -.->|Lock Target MAC & Ch| RX
        FUSE --> UI["Live AR Heatmap View\n+ Audio Geiger Cue\n+ Snapshot Log"]
    end
```

---

## 3. Phased Build Plan

### Phase 1 — Replicate & Extend the Video Stack (CSI + Passive Rogue Detection)
**Goal:** Reproduce The Action Lab's exact CSI pipeline, then extend it from pure motion sensing to **per-transmitter rogue detection**.  
**Estimated Cost:** ~\$35–\$55 | **Effort:** 1 weekend

#### Hardware
- **3× `ESP32-S3-DevKitC-1 (N16R8)`** — Prefer variants with an **IPEX/u.FL external antenna jack** (or a 0-ohm resistor swap option) so one board can later connect to a directional antenna.
- USB-C data cables + powered USB hub (or wall power for distributed room placement).
- Host machine: Any Linux (recommended for Phase 2 monitor-mode Wi-Fi tooling), Raspberry Pi, or Windows machine.

#### Steps
1. **Flash & verify baseline video setup:**
   - Clone [ruvnet/RuView](https://github.com/ruvnet/RuView) and flash `firmware/esp32-csi-node/` onto the 3 `ESP32-S3` boards using ESP-IDF.
   - Run the RuView UDP/WebSocket aggregator and connect [tmanish/raven-scope](https://github.com/tmanish/raven-scope) to confirm live CSI subcarrier amplitude/phase waveforms and through-wall motion response.
2. **Add Rogue-Signal Telemetry to the ESP32 Firmware:**
   - Enable promiscuous 802.11 capture alongside CSI callback (`esp_wifi_set_promiscuous(true)` + `esp_wifi_set_csi_rx_cb(...)`).
   - Emit structured UDP packets containing `{timestamp, node_id, channel, src_mac, bssid, frame_type, rssi, csi_len, csi_iq[]}`.
   - Implement a **channel-hop sweep mode** (channels 1–11 on 2.4 GHz) for discovery, plus a **channel-lock mode** once a suspicious MAC/BSSID is selected.
3. **Build the Allowlist & Rogue Detector (Python):**
   - Record a 24-hour baseline of all known household/office MACs, BSSIDs, SSIDs, and OUIs (vendor prefixes).
   - Flag anomalies automatically:
     - **Unknown BSSID / Hidden SSID** with strong local RSSI (> −65 dBm).
     - **Evil Twin:** Known SSID appearing from an unfamiliar BSSID, wrong OUI, or unexpected channel.
     - **Hidden Camera / Spy IoT Signatures:** Sustained high-rate uplink data frames from an unregistered MAC (especially Espressif, Tuya, HiSilicon, Realtek, or randomized-MAC OUIs).
     - **3-Node Coarse Zone Estimate:** Compare simultaneous RSSI across the 3 stationary ESP32-S3 nodes to tell you *which room/quadrant* the rogue signal is in before you even pick up the camera.

**Phase 1 Exit Criterion:** Place a spare phone hotspot or fourth ESP32 in another room; within 10 seconds the dashboard flags the unknown BSSID, displays its live CSI/RSSI stability, and identifies the nearest sentinel node.

---

### Phase 2 — Construct the "Wi-Fi Camera" (Optical + Directional RF Overlay)
**Goal:** Build a physical camera that renders glowing RF hotspots directly onto real camera video—filtered to **All Signals**, **Unknown/Rogue Only**, or a **Single Target MAC**.

Choose **Option 2A** (highest image quality, simplest calibration) or **Option 2B** (handheld "camcorder" for walking room-to-room). Both share the exact same RF front-end and Python/OpenCV rendering code, so you can build **2A first and detach the sensor head into 2B**.

#### Core Sensor Head (Shared by 2A & 2B — Convertible Tripod + Handheld) — ~\$135–\$290
- **Directional Antenna (Wideband + Wi-Fi):**
  - *Best all-spectrum single antenna (recommended for Wi-Fi + inter-band hunting):* **Wideband Log-Periodic Dipole Array (LPDA), 400 MHz–6 GHz** (~\$20–\$45 PCB or aluminum LPDA, SMA). Inherently directional with solid front-to-back ratio across sub-GHz, 1.2 GHz, 2.4 GHz, 3.5 GHz, 5 GHz, and 5.8 GHz—one antenna covers both Wi-Fi and every gap in between!
  - *High-gain Wi-Fi-only option:* **14–16 dBi Dual-Band 2.4/5 GHz Directional Flat Patch** (tighter beamwidth on Wi-Fi, swap via SMA bulkhead when focusing purely on Wi-Fi).
  - **Critical Mod:** Mount a thin **grounded aluminum/copper-tape reflector backplane** (for patch/Yagi) and keep a **20 dB inline SMA attenuator** on hand for close-range (<1 m) pinpointing.
- **RF Receivers (Pluggable via SMA Quick-Disconnect):**
  - **Wi-Fi (2.4 + 5 GHz):** Linux-friendly monitor-mode USB Wi-Fi adapter with external RP-SMA jack (e.g., **Alfa AWUS036ACM** / `MT7612U`, or `MT7921AU` / `RTL8812AU`) for per-MAC/BSSID filtering.
  - **2.4 GHz CSI (Video Stack):** One `ESP32-S3 (N16R8)` with u.FL -> SMA pigtail for OFDM subcarrier CSI amplitude/phase.
  - **Wideband / Inter-Band Non-Wi-Fi (100 kHz – 6 GHz):** **TinySA Ultra** (~\$140, ultra-portable USB sweep) **or** **HackRF One** running `hackrf_sweep` (~8 GHz/sec full-spectrum sweep from 1 MHz to 6 GHz) to catch sub-GHz bugs, 1.2 GHz/5.8 GHz analog cameras, cellular/DECT bugs, BLE/FHSS bursts, and any emitter hiding between Wi-Fi bands.
- **Optical Camera:** Standard wide-angle USB webcam (e.g., 90°–110° FOV 1080p UVC camera) or Raspberry Pi Camera Module 3 Wide, rigidly bolted parallel to the antenna boresight.
- **Compute:** Raspberry Pi 4/5 (4 GB+) with a small touchscreen/battery pack, **or** USB-tethered directly to a laptop for rapid prototyping.

#### Option 2A: Tripod Pan-Tilt "RF Thermal Camera" (Recommended First Build)
- **Extra Hardware (~\$35–\$55):** 2-axis Pan-Tilt bracket (metal-gear MG996R/DS3218 servos + `PCA9685` I2C PWM driver, or small steppers) + standard camera tripod mount.
- **How It Works:**
  1. Optical camera stays fixed (or stitches a wide reference frame) covering e.g. **90° horizontal × 60° vertical**.
  2. Pan-tilt rig sweeps the directional antenna across a grid (e.g., **15×10 = 150 pixels**, 6° spacing).
  3. At each `(az, el)` step, the receiver dwells **150–300 ms** on the locked target channel (or 50 ms for wideband power via TinySA/SDR), logging per-MAC peak/median RSSI and CSI variance.
  4. Total scan time: **~25–45 seconds** for a crisp full-wall RF photograph.
  5. Software maps `(az, el)` to camera pixel `(u, v)` via pinhole intrinsics, interpolates the grid, applies optional **Richardson-Lucy deconvolution** using the antenna's measured beam pattern to sharpen the hotspot, and alpha-blends a `TURBO`/`INFERNO` heatmap onto the optical photo.

#### Option 2B: Handheld "Point-and-Sweep" AR Rogue Hunter
- **Extra Hardware (~\$30–\$45):** Pistol-grip / camera-cage handle + **BNO085 9-DOF IMU** (fused orientation over I2C/USB, very low drift) + optional small headphone/buzzer for Geiger-counter audio pitch.
- **How It Works:**
  1. Lock onto the rogue BSSID/channel from Phase 1's detector (or select "Unknown Devices").
  2. Hold the rig like a camcorder and smoothly pan across the room.
  3. The BNO085 IMU + OpenCV optical flow tracks camera yaw/pitch relative to the starting frame; every received packet from the rogue MAC stamps its RSSI onto an angular spherical buffer, which projects live onto the viewfinder at 30 FPS.
  4. **Geiger-counter audio pitch** rises as boresight aligns with the emitter—so you can walk down a hallway, sweep walls/ceilings/desks, and zero in within inches.
  5. **Close-in Attenuation Trick:** Within 1–2 meters of a strong transmitter, RSSI saturates near −20 dBm. Keep a cheap **20 dB inline SMA attenuator** in your pocket (or unscrew the directional antenna to a bare stub/paperclip probe) to pinpoint the exact inch inside a power strip, smoke detector, or wall plate.

**Phase 2 Exit Criterion:** Hide a battery-powered ESP32 or phone hotspot inside a cardboard box or behind drywall in an unfamiliar spot. Option 2A localizes it within **±10–15°** on the composite photo; Option 2B lets you walk directly to the hiding spot in under 60 seconds.

---

### Phase 3 — Advanced Upgrade: True Real-Time Electronic "Wi-Fi Camera" (No Moving Parts)
**Goal:** Eliminate mechanical scanning/sweeping and get live **5–20 FPS Angle-of-Arrival (AoA)** overlays like a real RF video camera.  
**Estimated Cost:** ~\$450–\$1,200+ | **Effort:** Advanced multi-week RF DSP project

> [!NOTE]
> Only build Phase 3 after Phase 2 proves out your workflow. Mechanical/handheld directional imaging (Phase 2) is actually *more* resistant to multipath in cluttered indoor rooms and far easier to calibrate than phase-coherent arrays.

#### Two Viable Electronic Array Paths
1. **Path 3A — Phase-Coherent Multi-Channel SDR Array (MUSIC / Capon Beamforming):**
   - **Hardware:** 4-to-5 phase-coherent receiver channels sharing one local oscillator (e.g., **KrakenSDR** + 2.4/5 GHz downconverter front-end, or a coherent multi-RX SDR like **USRP X310/N310** or synchronized **ADALM-Pluto** / **BladeRF** array) feeding a 4-element uniform linear/circular antenna array spaced at $\lambda/2$ (~6.2 cm at 2.4 GHz, ~2.8 cm at 5 GHz).
   - **Algorithm:** Compute spatial covariance matrix $R_{xx}$ across antennas and run **MUSIC** (Multiple Signal Classification) to estimate azimuth (1D array) or azimuth + elevation (2D L-shaped/planar array) of multiple simultaneous emitters, projecting live glowing blobs onto a co-located webcam.
2. **Path 3B — Multi-Antenna Wi-Fi CSI AoA (SpotFi-Style):**
   - **Hardware:** A 3-antenna MIMO Wi-Fi card with CSI extraction support (e.g., Linux + `Intel 5300` CSI Tool, `PicoScenes` with `Intel AX210`/`QCA9300`, or `Nexmon CSI` on Broadcom/RPi) with matched-length coax cables to a $\lambda/2$-spaced 3-element antenna array.
   - **Algorithm:** Jointly estimate **Angle-of-Arrival (AoA)** and **Time-of-Flight (ToF)** across subcarriers (the *SpotFi* method). Separating by ToF lets you **identify the direct line-of-sight path and reject delayed wall reflections**, which is the holy grail for indoor rogue hunting.

---

## 4. Software Architecture (Single Workspace Repo)

When you're ready to start building code, we can scaffold a clean project (e.g., `wifi-hunter-cam/`) structured into modular components:

```text
wifi-hunter-cam/
├── firmware/
│   └── esp32-csi-rogue/        # Modified RuView ESP32-S3 firmware (CSI + promiscuous MAC/RSSI UDP)
├── sentinel/
│   ├── collector.py            # Ingests ESP32 UDP streams + Linux monitor-mode (scapy/tshark)
│   ├── baseline.py             # SQLite allowlist, OUI lookup, Evil Twin & burst-stream rules
│   └── zone_locator.py         # Multi-node RSSI/CSI coarse room localization
├── camera/
│   ├── calibration.py          # Camera FOV intrinsics + antenna boresight offset calibration
│   ├── pantilt_scanner.py      # Phase 2A servo raster controller + dwell-time sampling
│   ├── handheld_tracker.py     # Phase 2B BNO085 IMU + OpenCV optical-flow pose fusion
│   ├── rf_sources.py           # Unified reader: Monitor NIC / ESP32-S3 CSI / TinySA Ultra
│   └── heatmap_overlay.py      # Per-MAC angular buffer, optional deconvolution, OpenCV AR renderer
└── ui/
    └── dashboard.py            # Live target picker ("All" / "Rogue Only" / Specific MAC) + audio cue
```

---

## 5. Key Engineering Pitfalls & How We Handle Them

1. **Multipath Reflections ("Ghost Hotspots"):**
   - Just as Chapter 4 of the video notes, metal appliances, foil-backed drywall/insulation, mirrors, and concrete walls reflect 2.4/5 GHz waves strongly. A rogue transmitter behind you can create a glowing "reflection" on a refrigerator in front of you.
   - **Mitigation:** Always take **two scans from ~45°–90° apart** (true emitter stays fixed in 3D space; reflections shift like a mirror image), use a shielded backplane on the antenna, and use circular polarization or Phase 3B ToF filtering if upgrading later.
2. **Low-Duty-Cycle / Bursty Rogue Devices:**
   - A hidden camera that only transmits when motion is detected, or a beacon-less client device, might be silent during a brief 100 ms scan step.
   - **Mitigation:** Lock onto the rogue's exact channel (eliminating channel-hop dead time), correlate burst timing with Phase 1's always-on omnidirectional sentinel (normalize directional RSSI against simultaneous omnidirectional reference RSSI!), and increase dwell time when hunting sparse bursts.
3. **Boresight Misalignment:**
   - If the directional antenna points 8° off from the webcam's optical axis, every heatmap hotspot will appear shifted away from the actual object.
   - **Mitigation:** Run a 60-second **calibration routine** (`calibration.py`): place a test ESP32 beacon at a known visible point 3–4 meters away, run a sweep, and save the exact $(\Delta\text{az}, \Delta\text{el})$ offset.
4. **Legal & RF Safety Hygiene:**
   - Keep every receiver mode **100% passive (receive-only)**—no deauthentication frames, no jamming, no active probing of third-party networks. Passive RF reception and direction finding on your own premises is safe, clean, and non-disruptive.

---

## 6. Implementation Scope

Implemented in this repository covering:
- **Phase 1:** `ESP32-S3 (N16R8)` CSI + promiscuous rogue sniffer firmware + multi-node allowlist/anomaly detector.
- **Phase 2 (Convertible 2A + 2B):** Optical + directional RF camera engine supporting Pan-Tilt raster scans, handheld IMU/optical-flow sweeps, per-MAC filtering, and **full 300 MHz – 6 GHz wideband + inter-band non-Wi-Fi imaging** (TinySA Ultra, `hackrf_sweep`, Monitor NIC, ESP32-S3 CSI, and built-in physics simulator).
