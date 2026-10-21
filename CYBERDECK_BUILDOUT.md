# Scrapwired Cyberdeck — Buildout Reference

Master index for the **cyberdeck buildout** chat. The Raspberry Pi 5 "deckhub" is the hub;
Arduino devices hang off it over USB/Tailscale, flashed and controlled by `deckctl`. This file
is the reference home for all accessories, their firmware/files, and the deckhub services.

> Companion thread: **"Giga R1 WiFi firmware pin sniffing"** (session `local_01536dad…`) is the
> bench for probing *new/unknown* hardware over a direct GIGA link. Keep hardware RE there; keep
> the integrated deck here.

Auto-memory (loads in every chat in this folder): see `MEMORY.md` + `memory/` —
`giga-maker-deck`, `deckhub-controller`, `bimo-face-os`, `v833-sniffer-project`,
`road-scout-radar`, `spektrum-s100-charger`, `road-scout-radar`.

---

## Hub

**deckhub** — Raspberry Pi 5. `techup-dev0@100.100.233.56` (Tailscale). Flashes + controls all
Arduinos via **`deckctl`** (`~/.local/bin/deckctl`): registry of FQBN/BAUD/MATCH/SKETCH per device,
`deckctl flash|mon <dev>`. Devices resolve **by board name** (ttyACM numbers shuffle on reconnect).
- GIGA flash needs the DFU-path workaround (`dfu-util -p <path> -s 0x08040000:leave`) because the
  Nano ESP32's always-present DFU interface otherwise collides ("More than one DFU capable USB device").
- **SSH over the hotspot is flaky** — any long (flash-length) command drops ssh (exit 255). Pattern
  that works: write a self-contained `~/script.sh`, launch `setsid nohup bash ~/script.sh &`, poll a
  `~/*.done` flag. (deckhub-controller memory has the udev base64 dfu-util fix.)

## Accessories

| Device | Role | Firmware / files | Status |
|---|---|---|---|
| **GIGA R1 WiFi + Display Shield** | Touch UI "deck_pro" (7 tabs: HOME/DEVICES/GPS/MIC/SNIFF/RADAR/LOG) | `giga_deck_pro/` (also `giga_maker_deck/`) | Running; RADAR tab live |
| **Arduino Nano ESP32** | Standalone radar-detector brain (drives salvaged Road Scout MAX2870 front-end) | `roadscout_esp32/` (+ `roadscout_esp32_bringup/`) | **Flashed + verified** |
| **Road Scout RF front-end** | Salvaged Cobra Road Scout (MAX2870 PLL); X/K/Ka + 905nm laser | RE repo `Downloads/giga-radar/` | Locks; detecting (untuned) |
| **UNO Q "Pansie"** | Arduino UNO Q, agent mode; carries the drone GPS | — | On hotspot |
| **GPS ×2** | road-scout NEO-6M (SBAS) + drone module | `giga_gps_*/`, deckhub `~/gps_log/` | Logging |
| **Spektrum S100 charger** | ISDT-made USB-HID charger; candidate Bimo charge controller | `tools/s100_hid_probe.py` | Read-only probe works |
| **V833 display** | BIMO Command OS firmware (shell/views, mirror+hub, wifi AP/STA) | `firmware/` | See bimo-face-os memory |
| **GIGA UART/SPI sniffer** | Pin-sniffing new hardware (→ pin-sniffing thread) | `giga_uart_sniffer/`, `giga_spi_dump/` | Bench tool |

## deckhub services & tooling (`~/` on the Pi)

- **`radar_ingest.py`** — single reader of the Nano JSON stream. Relays `RADAR …` to the GIGA RADAR
  tab, logs alerts/events/15s-status to `~/radar_log/`, and:
  - **CAPTURE** (`~/radar_data/.capture` holds a label) → every frame to `frames_<label>_<date>.csv` (training set).
  - **DRIVE LOG** (`~/radar_data/.drive` holds a label) → one clean row per alert to
    `~/radar_log/drive_<label>_<date>.csv`: band, **frequency** (synth MHz / X-K-Ka), peak RSSI,
    duration, **GPS lat/lon/speed**. Start/stop: **`radar-drive start <label>|stop|status|log`**.
  - Runs at boot: `@reboot … flock -n ~/radar_log/.lock python3 ~/radar_ingest.py`.
- **`radar-cap start|stop|status|rows`** — labeled full-frame capture sessions.
- **`radar_tune.py`** — CFAR threshold stats + kSigma sweep from captured frames.
- **`radar_train.py`** — sklearn RandomForest on labeled frames → `~/radar_data/model.pkl`.
- **`mic_receiver.py`** — reads GIGA mic/sniff streams (WAVE16K / SNIFRAW) → `~/mic_rec/`.
- **`gps_log/roadscout_logger.py`** — logs NEO-6M fixes → `~/gps_log/roadscout_<date>.csv`
  (`utc,fix_quality,sats_used,hdop,lat,lon,alt_m,speed_kn,course,date`).

## Local source map (`C:\Users\Benjamin\Desktop\V833-display\`)

- `roadscout_esp32/` — radar detector firmware (CFAR, BLE NUS "RoadScout-Radar", NVS, JSON telemetry)
- `roadscout_esp32_bringup/` — PLL bring-up / lock proof
- `giga_deck_pro/` — GIGA touch UI
- `giga_maker_deck/`, `giga_gps_diag/`, `giga_gps_sbas/`, `giga_gps_log/` — GIGA dashboards / GPS
- `giga_uart_sniffer/`, `giga_spi_dump/` — **pin-sniffing bench firmware** (→ pin-sniffing thread)
- `firmware/` — V833 BIMO Command OS
- `tools/s100_hid_probe.py`, `deploy/` — charger probe + V833 deploy helpers
- `Downloads/giga-radar/` (separate repo) — full MAX2870 reverse-engineering reference

## Current status (2026-10-14)

- **Radar detector:** Nano flashed with tightened CFAR (trips ~1.289 V; `sim rssi 0.5` fires); BLE
  control via Serial Bluetooth Terminal / nRF Connect (NUS "RoadScout-Radar"); drive datalog live.
- **Open items:** band-calibrate synth → X/K/Ka (needs live HB100/LD2450 source); WiFi-UDP path to
  deck (needs SSID/pass + receiver); proper laser pulse detection; train model on labeled drives;
  GPS lockouts. Re-point the GPS logger (lost its port when the GIGA switched to deck_pro UI).

## Conventions (standing)

- deckhub permission/control commands drafted in **PowerShell** when the user runs them.
- The user runs all password/sudo auth themselves (never entered on their behalf).
- V833 firmware analysis stays to structure only — no credential/key harvesting from the image.
