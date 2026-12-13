# wifi-hunter-cam

> **Status: Work in Progress (Early Development)**  
> This repository is an active work-in-progress prototype and public backup.
> - **Implemented & tested in software:** Native C11 spectrum/inter-band classifier (`300 MHz–7.125 GHz`), CSI subcarrier DSP, rogue-signal detector, `hackrf_sweep`/TinySA/monitor CSV parsers, ESP32 UDP wire codec, optical-RF camera projection/deconvolution/PNG compositor, and a physics-based multi-band room simulator (verified via CTest on Linux GCC/Clang and Windows MSVC).
> - **Pending physical hardware verification:** On-board `ESP32-S3 (N16R8)` ESP-IDF flashing, live directional LPDA/patch antenna sweeps, live HackRF/TinySA/monitor-mode captures, and live webcam + pan-tilt/IMU hardware control.
> - **Review state:** Solo-maintained development baseline; independent human release-readiness review is pending per [`docs/RELEASE-READINESS-REVIEW.md`](docs/RELEASE-READINESS-REVIEW.md).

Portable **C11** RF sensing, rogue-signal hunting, and optical-RF **"Wi-Fi Camera"** engine + **ESP32-S3 (N16R8)** ESP-IDF CSI firmware.

Built from The Action Lab's *"Seeing Through Walls Using Nothing but Wi-Fi"* architecture (`RuView` CSI + `RavenScope`), extended into a practical, **100% passive receive-only** system for locating both **Wi-Fi (2.4 / 5 / 6 GHz)** and **non-Wi-Fi inter-band rogue transmitters (300 MHz – 6 GHz)**.

## What's Inside

- `firmware/esp32-csi-rogue/` — ESP-IDF C firmware for `ESP32-S3 (N16R8)` capturing OFDM subcarrier CSI + promiscuous 802.11 MAC/BSSID/SSID/RSSI over UDP.
- `include/wifi_hunter/` & `src/` — Zero-dependency C11 library + `wifi-hunter` CLI:
  - **Spectrum & Inter-Band Classifier (`bands.c`):** Maps Wi-Fi 2.4/5/6 GHz and every inter-band gap (315/433/915 MHz ISM, 700–2170 MHz cellular/DECT, 1.2 GHz analog cams, GPS L1, 2.5–5.15 GHz mid-gap, 5.8 GHz FPV video).
  - **CSI Subcarrier DSP (`csi.c`):** Per-subcarrier amplitude, unwrapped phase slope (ToF/LOS proxy), and EMA motion-disturbance scoring.
  - **Rogue Detector (`detector.c`):** Allowlist + Evil Twin, Hidden SSID, high-duty camera stream, CSI motion anomaly, 3-node strongest-RSSI zone localization, and per-1MHz wideband inter-band spike detection.
  - **High-Speed Ingest (`rf_sources.c`):** Cross-platform ESP32 UDP listener (Winsock2/POSIX), `hackrf_sweep` CSV parser (8 GHz/s), TinySA Ultra sweep parser, Linux monitor-mode CSV parser, and a physics-based multi-band room simulator (including a multipath fridge ghost and inter-band rogues).
  - **Optical-RF Camera Engine (`camera.c`, `image_io.c`):** Pinhole `(az, el) <-> (u, v)` projection, boresight calibration, noise-damped Richardson-Lucy deconvolution sharpening, automatic hotspot crosshairs, Geiger audio frequency mapper, and pure-C11 PNG composite writer.
- `tests/test_wifi_hunter.c` — Native C11 unit and end-to-end imaging test suite.

## Documentation

- [Build Plan & Architecture](docs/BUILD_PLAN.md)
- [Hardware Bill of Materials (BOM)](docs/HARDWARE_BOM.md)
- [Build, Calibration & Field-Hunting Guide](docs/BUILD_GUIDE.md)
- [Software Assurance Policy](docs/DO-178C-ASSURANCE-POLICY.md) · [Release-Readiness Review](docs/RELEASE-READINESS-REVIEW.md)

## Quick Build & Demo (Runs Without Hardware)

### Linux / macOS (GCC or Clang)
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
mkdir -p demo_out
./build/wifi-hunter bands
./build/wifi-hunter demo-scan demo_out
```

### Windows (Visual Studio / MSVC + CMake)
```powershell
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
New-Item -ItemType Directory -Force -Path demo_out | Out-Null
.\build\Release\wifi-hunter.exe bands
.\build\Release\wifi-hunter.exe demo-scan demo_out
```

`demo-scan` runs the physics-based multi-band room simulator through the detector and optical-RF camera engine, outputting four annotated 960×540 PNG camera composites:
1. `01_all_rf_300_6000mhz.png` — All emitters (allowlisted router + rogue Wi-Fi + inter-band non-Wi-Fi)
2. `02_rogue_wifi_2g4_5g.png` — Filtered to rogue 2.4 + 5 GHz Wi-Fi only
3. `03_interband_non_wifi.png` — Filtered strictly to inter-band non-Wi-Fi gaps (`300–2399 MHz`)
4. `04_target_mac_deconvolved.png` — Locked onto one specific rogue MAC with Richardson-Lucy deconvolution sharpening

## Legal & Operational Boundary

All capture and imaging modes in this repository are strictly **passive receive-only** (no packet injection, no deauthentication frames, no jamming).

## Contributing, Security & License

- Contributions follow [`CONTRIBUTING.md`](CONTRIBUTING.md), [`CODE_OF_CONDUCT.md`](CODE_OF_CONDUCT.md), and [`docs/DO-178C-ASSURANCE-POLICY.md`](docs/DO-178C-ASSURANCE-POLICY.md).
- Report security issues privately via [`SECURITY.md`](SECURITY.md).
- For usage questions and ideas, see [`SUPPORT.md`](SUPPORT.md).
- Licensed under the **GNU General Public License v3.0** — see [`LICENSE`](LICENSE).
