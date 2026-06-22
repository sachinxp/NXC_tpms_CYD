# NX TPMS — Architecture & User Guide

This document explains how the firmware is put together and how to use the
device day to day. For a quick start (wiring, build, flash) see
[`README.md`](README.md).

---

## 1. What it is

A standalone tyre-pressure monitor on the ESP32-2432S028R "Cheap Yellow Display"
(CYD). It listens for BLE TPMS sensors that advertise as Apple iBeacon frames
(with pressure/temperature packed into the Major/Minor/TX-power bytes), decodes
them, and renders a five-tyre dashboard on the 2.8" touchscreen. Everything —
pairing, thresholds, units, brightness, packet format — is configurable on the
device or from a phone over Wi-Fi, and persists in flash (NVS).

---

## 2. Runtime model (threads & data flow)

```
        ┌─────────────────────────── ESP32 ───────────────────────────┐
        │                                                              │
  BLE   │   NimBLE host task (core 0)                                  │
 adverts│   ─ scan callback: decode packet ─► match MAC ─► update      │
 ──────►│       g_readings[pos]  (+ discovery buffer)                  │
        │                         │  guarded by bleLock()              │
        │                         ▼                                    │
        │   loop() (core 1)       shared state                         │
        │   ─ alarmTick()  reads readings ─► buzzer / RGB LED / snooze │
        │   ─ uiTick()     reads readings ─► draw dashboard, touch     │
        │   ─ webTick()    BOOT button ─► SoftAP + web server          │
        │                                                              │
        └──────────────────────────────────────────────────────────────┘
```

- **BLE never blocks the UI.** Advertisements arrive on NimBLE's own task; the
  callback only does a quick decode + a mutex-guarded write, then returns.
- **Single UI/loop thread.** `alarmTick`, `uiTick` and `webTick` all run in
  `loop()` on core 1, so the touch UI and the web portal can't race each other.
- **The mutex (`bleLock`)** protects state shared with the BLE task:
  `g_readings[]`, `g_sensors[]`, the discovery buffer, and `g_fmt`. Pure config
  touched only by the loop thread (`g_settings`, `g_alarm`) needs no lock.

---

## 3. BLE decode (the important bit)

Sensors advertise iBeacon manufacturer data. As seen by NimBLE
`getManufacturerData()` the array **includes** the 2-byte company ID, so it is
25 bytes:

```
idx 0  1 | 2  | 3  | 4 ............ 19 | 20 21 | 22 | 23 | 24
    4C 00  02   15   FF..............E0   5D 1D   1F   PP   TT
   company  iBeacon   proximity UUID      Major   Mhi  PSI  Temp
```

- `pressurePsi = data[23] * pScale`  (raw byte → PSI)
- `tempC       = data[24] - 110`     (raw byte − offset)

All of length / indices / offset / scale live in `struct PacketFormat`
(`config.h`) and are editable at runtime (Settings → Packet Format, or the web
page) so a different sensor batch can be re-mapped without reflashing. The
decoder itself (`decode.cpp`) is pure C++ and is exercised by the host test in
`test/test_decode.cpp`.

> Android note: Android's `ScanRecord` strips the company ID, giving 23 bytes
> (PSI@21, temp@22). This firmware uses the 25-byte ESP32 convention.

---

## 4. Data model & persistence

| Struct | Persisted? | Holds |
|---|---|---|
| `SensorConfig g_sensors[5]` | yes | MAC ↔ position mapping, enable flag |
| `AlarmConfig  g_alarm` | yes | low/high PSI, high temp, snooze minutes |
| `Settings     g_settings` | yes | units, brightness, auto-brightness, stale/dead seconds |
| `PacketFormat g_fmt` | yes | packet length, indices, temp offset, pressure scale |
| `TyreReading  g_readings[5]` | no (runtime) | live PSI/temp, last-seen, muted flag |

Persistence is NVS via `Preferences` (namespace `"nxtpms"`). A `STORE_VERSION`
guards the layout: bump it when defaults change and the device rewrites
defaults on next boot. Touch calibration is stored under the same namespace.

**Current defaults:** low 26 PSI, high 36 PSI, high temp 80 °C, snooze 5 min,
units PSI + °C, brightness 200, old-reading after 5 min, no-signal after 10 min.

### Per-tyre status

Computed every tick by `deriveStatus()` (`logic.h`):

| Status | When | Colour |
|---|---|---|
| Not set | no MAC assigned | grey |
| OK | fresh and within limits | green |
| Old reading | no packet for > "old reading" time | **yellow** |
| Alarm | low/high PSI or high temp | red |
| No signal | no packet for > "no signal" time | red (+ red dot) |

A tyre raises the audible/visual **alarm** when it is in *Alarm*, or when it hits
*No signal* **after** having been seen at least once (a never-seen tyre is just
"not connected yet" and stays silent).

---

## 5. Using the dashboard

```
┌───────────────────────────────────────────────┐
│ NX TPMS                         AP ● SET        │  top bar
├───────────────────┬───────────────────┤
│ Front Left  │stripe│ Front Right │stripe│       │  2×2 tiles
│      33 PSI │      │      34 PSI │      │       │  big value + unit
│ ▓▓▓▓▓░░ 2.28bar 30°C  5s ago     │       │  gauge, temp, age
├───────────────────┼───────────────────┤
│ Rear Left   │ ...  │ Rear Right  │ ...  │       │
├───────────────────┴───────────────────┤
│ Spare  29 PSI  ▓▓▓▓░░░                   │       │  wide spare strip
└───────────────────────────────────────────────┘
```

- **Status is colour-only** — the coloured left stripe (green/yellow/red); a red
  dot appears top-right when a tyre is fully lost (no signal).
- **Tap a card:**
  - if it is **alarming** → snooze (the banner shows a `m:ss` countdown);
  - otherwise → **toggle mute** for that tyre (shows an "M" marker). Muted tyres
    don't sound the alarm. No pop-up pages.
- **Top-right "SET"** opens Settings. An **AP** badge shows when the Wi-Fi portal
  is running.

### Alarm behaviour

- A tyre going quiet gives **one short beep** when it first becomes "old reading".
- It sounds the **continuous alarm** (pulsing buzzer + red LED) once it crosses
  the no-signal timeout, or whenever pressure/temperature is out of range.
- **Snooze** silences for the configured minutes and **auto-re-arms** if the
  fault is still present when it expires; it clears automatically if the fault
  goes away.

---

## 6. Settings (touch)

Reached via **SET**. Each sub-screen has a Back arrow and a Save button.

| Screen | Does |
|---|---|
| Alarm Limits | low/high pressure, high temperature, snooze minutes |
| Units | PSI/BAR and °C/°F |
| Brightness | manual level + Auto (LDR) toggle |
| Signal Timing | "old reading after" and "no signal after" |
| Sensors | list of positions; remove (unassign) one; **swap** two positions; jump to pairing |
| Packet Format | length / pressure idx / temp idx / temp offset / pressure scale |
| About / Reset | packet counter, factory-reset pairings, recalibrate touch |

**Pairing:** Sensors → "Pair a new sensor" → tap a discovered row → pick a free
position. Assigned sensors disappear from the scan list; positions already taken
disappear from the picker until removed.

**Swap / rotate:** Sensors → "Swap tyres" → tap two positions to exchange their
sensors (and live readings) — handy after a tyre rotation. On the web page use
the **Swap / Rotate Tyres** card. Both call the same swap routine and persist.

---

## 7. Wi-Fi setup portal (touch-free)

For boards whose resistive touch doesn't work, press **BOOT** during normal
operation:

1. A SoftAP starts: SSID **`NX-TPMS-Setup`**, password **`tpms1234`**. The screen
   shows this for ~6 s, then returns to the dashboard (AP keeps running, shown by
   the **AP** badge, until the next reboot).
2. Join that Wi-Fi. A captive-portal redirect (DNS catch-all + the usual OS
   connectivity-check URLs) pops the page up automatically; otherwise open
   **`http://192.168.4.1`**.
3. The page (`webconfig.cpp`, served from PROGMEM) polls `/state` (JSON) every
   2 s and posts changes to `/set`, `/assign`, `/unassign`, `/rescan`. It manages
   every setting plus sensor scanning/assignment. The assign dropdown only shows
   free positions and won't refresh while you're choosing one.

BLE keeps scanning while the AP is up (Wi-Fi + BLE coexist). It uses more RAM, so
treat it as an occasional setup tool. Press BOOT again to re-show the info
screen; reboot to turn the AP off.

---

## 8. Display & touch (LovyanGFX)

`display_cyd.h` is a hand-written LovyanGFX board profile for the CYD: ILI9341
panel on SPI2 (HSPI), XPT2046 touch on SPI3 (VSPI) — the two controllers are on
**separate** buses — and an active-high PWM backlight (LEDC ch 7). Brightness is
`tft.setBrightness()`; auto mode maps a smoothed LDR reading to 0–255. Touch uses
a default mapping (no startup calibration); a saved calibration is applied if
present, and you can calibrate on demand from Settings → About.

---

## 9. Extending it

- **New sensor batch / different packet:** change `PacketFormat` defaults in
  `config.h`, or edit live via Settings → Packet Format / the web page.
- **Different board revision:** all pins are in `config.h`; the display/touch
  profile is in `display_cyd.h`.
- **Add a setting:** add the field to the relevant struct in `types.h`, a
  `storageSaveX()` if it's a new group, a touch sub-screen in `ui.cpp`, and a
  `/set` key + form control in `webconfig.cpp`.
- **SD logging (stub):** SD pins are defined but unused; `loop()` is the place to
  append CSV rows.

---

## 10. Troubleshooting

| Symptom | Try |
|---|---|
| Upload fails to connect | hold BOOT during "Connecting…", or lower `upload_speed` to 460800 |
| Blank/white screen | verify the display pins in `config.h` against your board |
| Touch is off | Settings → About → Recalibrate touch |
| No readings | confirm the sensor's MAC is assigned; watch the serial log (115200) for decoded packets; check Packet Format |
| Resets when opening the Wi-Fi portal | RAM pressure from Wi-Fi+BLE — ask to have BLE paused while the AP is active |
| A paired sensor shows in the scan list | it shouldn't — assigned MACs are filtered at the source; re-check the assignment |

---

## 11. Host test

```
g++ -std=c++17 -I src test/test_decode.cpp src/decode.cpp -o build_test
./build_test
```

Verifies the decode example (`…1F 21 8C` → 33 PSI / 30 °C), malformed-packet
rejection, unit conversions, and every status transition.
