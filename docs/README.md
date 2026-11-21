# BIMO Command OS — V833 display firmware

The salvaged 1600×720 Allwinner V833 "mirror dash display" rebuilt as the
command-and-control screen for BIMO (Pi 5), the cyberdeck, the radar-detector
project and the channel. Stock boot chain is untouched; our static ARM binary
replaces the stock `sdvcam` app via `/etc/tc_hook` on the writable overlay.

```
 phone (Android app)  ─┐  wifi AP "BIMO-DECK" 192.168.43.1 / or joins your wifi
 Pi 5 (bimo_agent)    ─┼─ TCP 5833 mirror  (MJPEG / framed BMR1 + touch back-channel)
 cyberdeck (agents)   ─┼─ TCP 5834 hub     (telemetry, controls, log, events, radar)
 OBS bridge           ─┘  UDP 5832 beacon  (auto-discovery)
 cyberdeck ── USB-C NCM 192.168.7.1 (Linux hosts; adb stays alongside)
```

## Views
Since 1.3.0 the left rail has five large buttons (HOME, MAP, MIRROR, CAMS, RADAR); BIMO, DECK PC, STUDIO and SYSTEM open
from the HOME tiles. Rail buttons and HOME tiles act on touch-down. See HANDOFF 8n.

| View | What it does |
|---|---|
| HOME (index `V_DECK`) | drive page: a NAVIGATE tile (next turn, speed, limit, STOP ROUTE), six place buttons (three favorites, two recent lookups, PLACES) and a tile per other view with its state. PLACES lists every favorite and lookup, with EDIT to save or remove (HANDOFF 8o). The STATUS tile opens the former dashboard: links (wifi/usb/mirror), connected nodes, events, camera boxes, BIMO quick telemetry, system meters, radar status, quick actions |
| MIRROR | screen mirror: source tabs, FIT/FILL, touch forwarding, Android keys (back/home/recents/volume), fullscreen, red END button (sends BYE to the source and closes the session; clients exit instead of reconnecting), live stats; empty state shows the address + how to connect |
| GPS | position from any node publishing `gps` (cyberdeck receivers via deck_agent.py: deck-hub u-blox, cyberbuff road-scout, phone-via-deck; or the phone directly via DeckD): speed, heading/compass, lat/lon, altitude, fix/sats/HDOP, UTC, trip meter, AUTO/DECK/PHONE source choice, 1 Hz CSV log to the SD card. MAP mode: the deck's own rendered map (deck_map.py on the Pi streams 960x640 JPEG frames as a 'map' role mirror source - tiles, route, destination, deck marker), directions banner, NAVIGATE TO (keyboard) + STOP driving the Pi's nav. DETAILS mode: compass + directions + sources |
| CAMS | front (gc2083 MIPI) / rear (tp9950 AV) large view, thumbnails, luma/motion/signal readouts, 3×3 grid, rear auto-takeover toggle, fullscreen |
| RADAR | detector panel: band, frequency, 9-segment strength, direction, speed/limit, mode, mute/tones/mode/test controls, alert history. Alerts also raise a banner on every view and play tone patterns |
| BIMO / DECK PC / STUDIO | node panels: telemetry tiles, controls the node registered (buttons/toggles/sliders, grouped), node log. STUDIO shows a LIVE badge when a red toggle (stream/record) is on |
| SYSTEM | network (AP/STA/off, SSIDs + passwords with on-screen keyboard, scan, USB tether, apply), display & behaviour (brightness, volume, toggles, touch calibration + sensitivity), **cameras** (per camera: auto/manual white balance, RGB gains, brightness, contrast, saturation, flips), about + CPU chart + internal log, touch diagnostics |

## Build & deploy
```bash
bash firmware/build.sh            # ARM GNU 13.3 (build/tc), LVGL 9.2 archived in firmware/obj; fails if the binary is over the 1 MB flash slot
```
```powershell
.\deploy\push-bimo.ps1 -Shot      # dev loop: run from /tmp over adb, grab a screenshot (deploy\ui_shot.png)
.\deploy\install-bimo.ps1         # permanent: extend-partition tail + /etc/tc_hook + S99zdiag, then reboot
```
Headless testing from the PC: `adb forward` 5833/5834 are set by push-bimo.ps1, so
`python clients\linux\bimohub.py --host 127.0.0.1 --view mirror` and
`ffmpeg -f gdigrab -framerate 10 -i desktop -vf scale=1280:-2 -pix_fmt yuvj420p -q:v 7 -f mjpeg tcp://127.0.0.1:5833`
exercise the whole stack without wifi.

## Hardware facts used by the firmware
- Display: disp2 layer on ION buffers, UI rendered landscape and rotated by the G2D engine (cmd 0x55) into the portrait panel. Brightness via disp2 ioctl 0x102 + sysfs backlight.
- Touch: GT911 read directly on `/dev/i2c-3` (the in-kernel driver reports 0,0). Landscape config 1600×715.
- Cameras: V4L2 multiplanar NV12; front converted at 800×450 ≤20 fps, rear 440×248. Since 1.2.0 both cameras are in standby (device closed) unless the CAMS view is selected or a snapshot holds them on; the rear one stays in a cheap signal-watch mode while "rear auto-takeover" is on. See HANDOFF 8m.
- Audio: mic = internal codec (`hw:0,0`, 16 or 48 kHz mono, boost + gain set on boot). Speaker = I2S card (`hw:1,0`, 16 kHz stereo) through an external amplifier enabled by the `spk_en` GPIO-LED; the codec line-out is not wired to it. Tone generator for alerts with software volume.
- Wifi: AP6334 (`bcmdhd.ko`, firmware in `/etc/firmware/ap6334`). USB: configfs gadget, `ffs.adb` + `ncm.usb0`.
- Settings: `/etc/bimo.conf` on the jffs2 overlay (backed up to the SD card when present).
- microSD (`/dev/mmcblk0`): mounted at `/mnt/sd` with hot-plug, whatever FAT/exFAT filesystem it carries (the stock dashcam's FAT32 superfloppy is kept as is). `/mnt/sd/bimo/` holds per-boot logs, camera snapshots (CAMS > SNAPSHOT TO SD, or hub view `snap_front`/`snap_rear`) and config backups. The kernel has no swap support, so the card cannot extend RAM.
- Camera colour: the raw sensor path has no working hardware AWB; the firmware does a mid-tone gray-world white balance in software, with manual overrides in SYSTEM > CAMERAS.

## Known limits
- USB NCM to a **Windows** host enumerates but this 4.9 kernel drops Windows' NTB framing ("Wrong NDP SIGN"); Linux hosts work. Windows uses adb forwarding.
- JPEG decode is software (TJpgDec): senders must use 4:2:0 (or 4:4:4 with 1×1 sampling) baseline JPEG; ~12 fps at 1280×720. H.264 via the Cedar VE is the upgrade path (stock libs are musl-linked, so it needs a from-scratch VE driver client).
- Android app must be built in Android Studio (`clients/android`).

## Cyberdeck integration (2026-10-21)

- The MIRROR view shows a **CYBERDECK tab row** (STATS / RADAR / RAD / MAP / MAP SET / CAM / SNIFF / HMMD / BIMO / STUDIO / PAGE >) while
  the deck agent is on the hub. A tap sends ctrl `tab_<id>` to the agent, which POSTs `/ui/tab` on the Pi's cyberdeck app; the deck window
  polls `/state.ui_tab` and follows, and reports its own tab back (`{"report": tab}`) so the lit tab tracks the deck. If no deck mirror
  runs, the tap also asks the agent to start one (`mirror`). `MIRROR ALL` captures every Wayland output together (DSI-2 + GAUGE-1, 1600x480).
- Hub messages added: `gps` (position sources), `nav` (driving directions from the Pi's nav.py), `cmd` (display -> node, a control with
  text: `nav_go`). The hub now parses up to 640 JSON tokens per line (a controls batch of ~30 buttons) and 12 KB lines.
- `deck_map.py` (clients/linux) renders OpenStreetMap tiles (cached under ~/bimo/tiles) with the route from `/gev/route`, the destination
  and the deck marker, and streams 960x640 JPEGs to port 5833 with hello role `map`; such a source never shows in the MIRROR view and is
  never auto-activated - the GPS view activates it in MAP mode. Controls on the DECK PC view: MAP STREAM, ZOOM +/-, ZOOM AUTO, HEADING UP.
  CARTO basemaps now answer "API KEY REQUIRED" without a key, so OSM (dimmed to the dark UI) is the default.
- DeckD 2.8 (AI-Cyberdeck `bimo-display` branch) has a "BIMO display" tool: mirror the phone (BimoMirrorService, touch back through the
  BimoTouchService accessibility service), GPS to the display (BimoHub on 5834, fed by PhoneSensorsService), and "Mirror the deck"
  (POST /display/link on the cyberdeck app, which runs ~/bimo/bimo-mirror.py on the Pi).
