# Build, Calibration & Field-Hunting Guide

## 1. Building the Native C11 Engine

### Windows (Visual Studio / MSVC + CMake + Ninja)
```powershell
cmd /c "`"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat`" && cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build --output-on-failure"
```

### Linux (Ubuntu / Debian / Raspberry Pi — GCC or Clang)
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

---

## 2. Flashing the ESP32-S3 Nodes (Phase 1 — Video Stack)

1. Install ESP-IDF v5.2+ on Linux or Windows.
2. Flash 3 `ESP32-S3 (N16R8)` boards with distinct `WH_NODE_ID` values (`1`, `2`, `3`) pointing `WH_COLLECTOR_IP` at your host:
   ```bash
   cd firmware/esp32-csi-rogue
   idf.py set-target esp32s3
   idf.py -DWH_NODE_ID=1 -DWH_COLLECTOR_IP="192.168.1.100" build flash
   ```
3. Start the host UDP listener:
   ```bash
   ./build/wifi-hunter sentinel-udp 5510
   ```
4. Place the 3 boards in separated corners of the building/room to get both **through-wall CSI motion sensing** (matching the video) and **3-node strongest-RSSI zone localization** for rogue 2.4 GHz Wi-Fi emitters.

---

## 3. Inter-Band Wideband Sweeping (300 MHz – 6 GHz)

To catch non-Wi-Fi rogue sources hiding **between** the Wi-Fi bands (315/433/915 MHz RF bugs, 700–2170 MHz cellular/DECT bugs, 1.2 GHz analog spy cameras, 1.575 GHz GPS jammers, 2.5–5.1 GHz telemetry/UWB, 5.8 GHz analog FPV video):

### Live Pipe from `hackrf_sweep` (Linux / Raspberry Pi)
```bash
# First 50 sweep lines learn the room's normal ambient RF floor per 1 MHz bin;
# anything popping >12 dB above floor triggers an immediate band-classified alert.
hackrf_sweep -f 300:6000 -w 1000000 | ./build/wifi-hunter parse-hackrf - 50
```

### Live / Captured Sweep from TinySA Ultra
```bash
./build/wifi-hunter parse-tinysa tinysa_capture.csv 50
```

---

## 4. Camera-to-Antenna Boresight Calibration (60 Seconds)

Before trusting hotspot alignment on optical video:
1. Place a known test beacon (e.g., a spare ESP32 or phone hotspot) visibly at the optical center `(0°, 0°)` roughly 3–4 meters away.
2. Run a quick pan-tilt scan and note the peak RF bearing `(measured_az, measured_el)`.
3. Compute the boresight offset:
   ```bash
   ./build/wifi-hunter calibrate 0.0 0.0 <measured_az> <measured_el>
   ```
4. Apply that `(az_offset, el_offset)` in your camera config so RF crosshairs land directly on the physical object.

---

## 5. Field SOP: Defeating Multipath "Ghost Hotspots"

Microwaves (especially 2.4–5.8 GHz) bounce cleanly off refrigerators, metal filing cabinets, mirrors, and foil-backed insulation. A hidden transmitter behind you or across the room can paint a convincing secondary "ghost" hotspot on a metal surface.

**Three rules to separate a real emitter from a reflection:**
1. **Two-Angle Triangulation:** Take a second scan from 45°–90° to the side. A real emitter stays pinned to the same physical object; a mirror reflection slides across the metal surface.
2. **Shield the Rear:** Keep the grounded aluminum/copper-tape backplane mounted behind your LPDA or patch antenna so rear-lobe signals behind your back cannot leak into the viewfinder.
3. **Close-In Attenuation:** Within 1 meter of a hotspot, insert the **20 dB inline SMA attenuator** (or detach the LPDA and use a 3 cm stub) so the signal drops back into linear range and pinpoints the exact outlet, smoke detector, ceiling vent, or shelf item.

> **Legal / Safety Boundary:** Every mode in `wifi-hunter-cam` is strictly **100% passive receive-only** (no packet injection, no deauthentication frames, no jamming).
