# NX TPMS — ESP32 "Cheap Yellow Display" standalone receiver

A standalone, screen-based tyre-pressure monitor for the **ESP32-2432S028R**
("Cheap Yellow Display" / CYD). It BLE-scans for the same iBeacon-format TPMS
sensors as the NX TPMS Android app and shows live pressure/temperature for five
tyres on its own 2.8" touchscreen — no phone required.

Firmware stack: **NimBLE-Arduino** (BLE) + **LovyanGFX** (ILI9341 + XPT2046) +
**Preferences/NVS** (persistence), built with **PlatformIO**.

---

## Features

- Continuous, non-blocking BLE scan; decodes iBeacon manufacturer data.
- Five positions: Front Left, Front Right, Rear Left, Rear Right, Spare.
- Always-visible pressure (PSI **or** BAR) and temperature (°C **or** °F).
- Per-tyre status with colour coding: Normal (green) / Stale (amber) /
  Alarm or No-signal (red), plus a live "N s ago" counter.
- Low-PSI / high-PSI / high-temperature alarms → buzzer + red RGB LED, with a
  snooze (auto-re-arms while the fault persists).
- Tap a card: if it's alarming it snoozes (dashboard shows the m:ss countdown);
  otherwise it toggles that tyre's mute. No pop-up pages.
- A tyre that goes quiet gives a single beep when it becomes an "old reading"
  (yellow), and the continuous alarm sounds once it hits the no-signal timeout
  (red dot).
- Power-on chime, and a **Wi-Fi setup portal** (press BOOT) for boards whose
  touch panel doesn't work — see below.
- Swap/rotate: exchange the sensors between any two positions (on screen and on
  the web page) — useful after a tyre rotation.
- Touch settings: scan & pair sensors, assign positions, thresholds, units,
  brightness (manual + LDR auto), stale/dead timeouts, a live **Packet Format**
  editor (length / indices / temp offset / pressure scale, for new sensor
  batches without a reflash), and factory reset.
- All configuration persists across power cycles in NVS.

---

## Hardware (CYD pinout used by this firmware)

| Function | GPIO | Notes |
|---|---|---|
| TFT MISO / MOSI / SCLK | 12 / 13 / 14 | ILI9341 on SPI2 ("HSPI") |
| TFT CS / DC / RST | 15 / 2 / -1 | RST tied to board reset |
| TFT backlight | 21 | active-HIGH, PWM (LovyanGFX Light_PWM) |
| Touch CLK / CS / MOSI / MISO / IRQ | 25 / 33 / 32 / 39 / 36 | XPT2046 on SPI3 ("VSPI") |
| RGB LED R / G / B | 4 / 16 / 17 | common-anode, active-LOW |
| LDR (ambient light) | 34 | input-only ADC |
| Buzzer | 26 | via on-board transistor; LEDC tone |

GPIO 34/35/36/39 are input-only. Display and touch are on **separate** SPI
buses. Pins are defined in [`src/config.h`](src/config.h). **Board revisions
differ — verify against your board's silkscreen before flashing.**

---

## Build & flash

1. Install [PlatformIO](https://platformio.org/) (VS Code extension or CLI).
2. From this folder:
   ```
   pio run                 # compile
   pio run -t upload       # flash over USB (CH340) @ 921600
   pio device monitor      # serial @ 115200 — shows decoded packets
   ```
   Libraries (NimBLE-Arduino, LovyanGFX) are pulled automatically via
   `lib_deps` in [`platformio.ini`](platformio.ini).
3. **Touch:** boots straight to the dashboard using a default touch mapping — no
   startup calibration. If taps feel off, calibrate once from *Settings → About →
   Recalibrate touch* (stored in NVS and reused on later boots).
4. Pair sensors: *Settings → Sensors → Pair a new sensor*. Wake a sensor
   (slightly inflate/deflate the tyre), tap its row, then pick a position. The
   pairing screen stays open so you can pair several in a row.

---

## Wi-Fi setup portal (no touch needed)

Press the on-board **BOOT** button during normal operation to bring up a Wi-Fi
access point and web page where **every** setting — including scanning and
assigning sensors — can be managed from a phone or laptop. This is the fallback
for CYD boards whose resistive touch panel doesn't respond.

1. Press **BOOT**. The screen shows the SSID, password and address for ~6 s,
   then returns to the normal dashboard (an **AP** badge in the top bar shows
   the portal is still running). The access point stays up until the next reboot.
2. Join Wi-Fi **`NX-TPMS-Setup`** (password **`tpms1234`**). Most phones/laptops
   pop the page up automatically (captive portal); if not, open
   **`http://192.168.4.1`**.
3. The page lists tyres, nearby sensors (assign each to a free position), and all
   alarm/unit/brightness/timing/packet settings. Changes save to NVS instantly.
4. The dashboard and touch keep working while the portal is active. Press **BOOT**
   again to re-show the connection-info screen. Reboot to turn the AP off.

BLE scanning keeps running while the portal is up (Wi-Fi + BLE coexist), so
sensor discovery works from the web page. Note this uses more RAM than normal
operation; it's intended as an occasional setup tool, not a permanent mode.

---

## BLE TPMS protocol

Sensors advertise as **Apple iBeacon** manufacturer-specific data; the
Major/Minor/TX-power fields are repurposed to carry the reading. As seen by
NimBLE's `getManufacturerData()` (which **includes** the 2-byte company ID), the
array is **25 bytes**:

```
4C 00 | 02 | 15 | FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFE0 | 5D 1D | 1F | 21 | 8C
^Apple ^typ ^len ^16-byte UUID                      ^Major  ^Mhi ^PSI ^Temp
```

| Index | Repurposed as |
|---|---|
| 23 (`length-2`) | **Pressure (PSI)** = raw byte → `0x21 = 33 PSI` |
| 24 (`length-1`) | **Temperature (°C)** = raw byte − 110 → `0x8C(140) = 30 °C` |

> ⚠️ **Offset caveat.** On **Android**, `ScanRecord` strips the 2-byte company
> ID, so the array is 23 bytes (pressure @21, temp @22). On **ESP32/NimBLE** the
> company ID is **included**, so it is 25 bytes (pressure @23, temp @24). This
> firmware uses the 25-byte/ESP32 convention. The offsets, length, temperature
> offset and pressure scale are named, editable constants in
> [`src/config.h`](src/config.h) (`struct PacketFormat`) so a different sensor
> batch can be re-mapped without code changes.

Identification: an advertisement is treated as a TPMS sensor when the
manufacturer-data length matches **and** the company ID/iBeacon prefix match
(optionally the UUID marker — see `REQUIRE_UUID_MARKER`), or simply when its MAC
is already assigned. Readings are matched to tyres by MAC.

---

## Architecture

- **NimBLE host/scan task (core 0):** the scan callback decodes each advert and,
  under a mutex, updates `g_readings[]` (per-tyre live values) and a small
  discovery buffer used by the pairing screen (assigned MACs are excluded at the
  source). See [`src/ble_tpms.cpp`](src/ble_tpms.cpp).
- **`loop()` (core 1):** UI render + touch + alarm engine + auto-brightness +
  the Wi-Fi portal, at ~5 fps, redrawing only changed dashboard tiles to avoid
  flicker. See [`src/ui.cpp`](src/ui.cpp), [`src/alarm.cpp`](src/alarm.cpp).
- Shared state is guarded by `bleLock()`/`bleUnlock()`. Scanning never blocks
  the UI. The web handlers and the touch UI both run in `loop()`, so they share
  `g_settings`/`g_alarm` without extra locking; only `g_sensors`/`g_readings`/
  `g_fmt` (also touched by the BLE task) need the lock.

| File | Responsibility |
|---|---|
| `config.h` | pinout, BOOT pin, packet format, conversions |
| `types.h` | data model (positions, configs, readings, MAC helpers) |
| `decode.{h,cpp}` | pure iBeacon → PSI/°C decoder (host-testable) |
| `logic.h` | pure per-tyre status + alarm-condition derivation |
| `ble_tpms.{h,cpp}` | NimBLE scan, matching, discovery buffer |
| `storage.{h,cpp}` | NVS persistence (sensors, alarm, settings, packet, touch cal) |
| `hardware.{h,cpp}` | RGB LED, buzzer (+startup tone), LDR |
| `display.{h,cpp}` + `display_cyd.h` | LovyanGFX CYD profile, theme, brightness, touch cal |
| `alarm.{h,cpp}` | alarm + one-shot "old reading" chirp, buzzer/LED, snooze |
| `ui.{h,cpp}` | dashboard, scan/pair, settings (incl. packet format), touch |
| `webconfig.{h,cpp}` | BOOT-button Wi-Fi setup portal (SoftAP + captive web UI) |
| `main.cpp` | boot + loop wiring, core pinning |

A full screen-by-screen and data-flow walkthrough is in
[`ARCHITECTURE.md`](ARCHITECTURE.md).

---

## Host unit test (no board needed)

The decoder and status logic are pure and can be tested on your PC:

```
g++ -std=c++17 -I src test/test_decode.cpp src/decode.cpp -o build_test
./build_test
```

It verifies the acceptance example (`…1F 21 8C` → **33 PSI / 30 °C**), malformed
packet rejection, unit conversions, and every status transition
(Normal/Alarm/Stale/No-signal/Unassigned).

---

## Acceptance criteria → where it lives

- Decodes `…1F21 8C` → 33 PSI / 30 °C — `decode.cpp` (+ host test).
- Five assignable positions; mapping + thresholds persist — `storage.cpp`, UI
  pairing/threshold screens.
- Dashboard updates within ~1 s; "last seen" ticks live — `ui.cpp` dashboard.
- "Old reading" / "No signal" states (timings configurable in Settings →
  Signal Timing; defaults 5 min / 10 min) — `logic.h::deriveStatus`.
- Low/high PSI + high-temp alarms → buzzer + red LED; snooze re-arms —
  `alarm.cpp`.
- Scan screen hides assigned MACs, pairs several without exiting — `ui.cpp`
  scan/pair.
- Units (PSI/BAR, °C/°F) + brightness (manual + LDR-auto) — Settings.
- UI stays responsive while scanning — NimBLE callback + mutex architecture.

---

## Notes

Open-source. "Apple", "iBeacon" and any sensor brand names are the property of
their respective owners. This is a working starting firmware; because exact CYD
board revisions differ, verify the pinout against your board before flashing.
