# BIMO Command OS on the V833 display: hand-off (2026-10-21)

Everything a new owner needs to build, flash and extend the firmware on the salvaged
1600x720 dash display, plus the deck-side scripts that feed it. Written for the
cyberdeck session taking the project over; `docs/README.md` is the architecture
overview, `deploy/README.md` the flashing cheat-sheet, `clients/README.md` the
Pi/phone/PC clients.

## 1. The board

| Item | Fact |
|---|---|
| Board | T86_V213_ABD3, Allwinner **V833** (single Cortex-A7 @ 1.2 GHz, NEON), 256 MB DDR3 (253 MB usable), Puya SPI NOR 16 MB |
| OS | stock Tina Linux, kernel **4.9.118** (sun8iw19), musl userspace, busybox; stock dashcam app `sdvcam` (we bypass it, never removed) |
| Panel / touch | 1600x720 landscape through disp2 + G2D (hardware 90 deg rotate, cmd 0x55); **GT911** touch on `/dev/i2c-3`, read directly (the kernel driver reports 0,0) |
| Cameras | front **gc2083** 1920x1080 (V4L2 mplane NV12, converted to 800x450), rear **tp9950** AV-in 960x1080 (to 440x248) |
| WiFi | AP6334 (`bcmdhd.ko`, firmware under `/etc/firmware/ap6334/`); `frameburst=1` in its `config.txt`; nl80211 power save off by the app |
| Audio | mic = codec `hw:0,0`; speaker = I2S card `hw:1,0` @ 16 kHz stereo through an external amp enabled by `/sys/class/leds/spk_en/brightness` |
| SD card | `/dev/mmcblk0`, FAT32 superfloppy (stock), mounted at `/mnt/sd`; no swap support in this kernel |
| USB | `adb` gadget, device serial **bimo0001** (VID:PID 18d1:d002); plus a CDC-NCM gadget `ncm.usb0` 192.168.7.1 (works with Linux hosts; Windows drops it: "Wrong NDP SIGN") |
| Watchdog | `/dev/watchdog0`, armed by the app once the UI is up (16 s), fed by a thread |
| Flash layout (mtd) | boot0 / uboot / boot / rootfs (squashfs) / **overlay** (jffs2, the writable `/etc`) / **extend** (tail unused by stock: our binary lives there from block 2048) / data; readbacks of every stock partition are in `deploy/*_stock.bin`, full 16 MB dumps in `flash_dump_original.bin` (untouched) and `flash_dump.bin` |
| Serial | pads mapped in `V833_board_notes.md`; boot log captured with the GIGA sniffer in `boot_log.txt` |

## 2. Build

- Toolchain: **arm-gnu-toolchain 13.3.rel1 mingw-w64 arm-none-linux-gnueabihf** (Windows, used from Git Bash).
  It is expected at `build/tc/<toolchain dir>/bin/arm-none-linux-gnueabihf-gcc.exe` (the zip `build/arm-toolchain.zip`,
  254 MB, is kept locally; `build/` is not in git). Any arm-none-linux-gnueabihf GCC that can link `-static` glibc works.
- LVGL **9.2.3** source at `build/lvgl` (not in git: clone the 9.2.3 tag of lvgl/lvgl there). `firmware/lv_conf.h` is ours.
- `bash firmware/build.sh` compiles LVGL once into `firmware/obj/liblvgl.a` (delete it to rebuild LVGL, e.g. after a
  `lv_conf.h` change), then the app: `-O2 -g -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard -static`. Output
  `firmware/bimo` (stripped, ~980 KB) and `firmware/bimo.dbg` (symbols for `addr2line` on crash backtraces).
- The script `unset`s `MSYS_NO_PATHCONV` itself (gcc.exe needs MSYS path conversion). Build from Git Bash, not PowerShell.
- Gotcha: LVGL's `lv_label_set_text_fmt` has no `%f`; format floats with libc `snprintf` first or the va_args
  misalign and the app crashes (then the watchdog reboots the board).

## 3. Flash / run

Everything goes over adb (`adb devices` shows `bimo0001`). Scripts in `deploy/` (PowerShell, run from the project root).

- Dev loop: `deploy\push-bimo.ps1 [-Log] [-Shot]` pushes `firmware\bimo` to `/tmp`, restarts it, sets forwards
  `localhost:5833` (mirror) and `localhost:5834` (hub); `-Shot` saves a screenshot. **Order matters**: push to
  `/tmp/bimo_new` first, then `killall bimo; mv; start` in one shell. Killing bimo before a slow push trips the 16 s
  watchdog and the board reboots mid-push (the script does it right; do the same by hand).
- Permanent: `deploy\install-bimo.ps1` writes the binary to the extend partition tail (`/dev/mtdblock4`, bs 4096,
  seek 2048), verifies the padded md5 by reading `/dev/mtd4` after `drop_caches` (the first NOR write is silently
  dropped by the mtdblock cache every time; the script rewrites once and re-verifies), rewrites `/etc/tc_hook` with
  the block count, installs `/etc/init.d/S99zdiag`, brings WiFi down and does `reboot -f` (a plain `reboot` can hang
  the board in the WiFi driver).
- Boot path: stock `S12app` runs `/etc/tc_hook` (on the jffs2 overlay) which `dd`s the extend tail to `/tmp/bimo` and
  execs it instead of `sdvcam`. `S99zdiag` builds the adb+NCM composite gadget ~12 s after boot. Remove `/etc/tc_hook`
  to fall back to the stock app. Recovery over FEL (`flash-bimo.ps1`, `restore-stock.ps1`, overlay helpers) is documented
  in `deploy/README.md`; the overlay/boot images are in `deploy/`.
- Logs: `/tmp/bimo.log` (tmpfs, lost on reboot) and a copy per boot on the SD card `/mnt/sd/bimo/logs/bimo_NNNN.log`
  (crash handler backtraces land there). `kill -USR1 $(pidof bimo)` dumps the UI as `/tmp/ui.bgra` (800x360 BGRA,
  `ffmpeg -f rawvideo -pixel_format bgra -video_size 800x360 -i ui.bgra ui.png`).
- Config: `/etc/bimo.conf` (key=value; written by the app; backed up to `/mnt/sd/bimo/backup/`). GT911 register config
  is in `/etc/gt911_config.bin`. The app's REBOOT button and the hub `wifi` message both save the config first.

## 4. Networking

- STA mode: `wifi_mode=sta`, `sta_ssid`, `sta_pass`, optional `sta_bssid` (lock to one AP) and `sta_avoid`
  (space-separated BSSIDs written as `bssid_blacklist`). wpa_supplicant + udhcpc. If STA fails for 60 s the app
  falls back to its own AP.
- AP mode (fallback or chosen): SSID **BIMO-DECK**, pass `bimo-deck-2026` (default in `sysmon.c`), hostapd + udhcpd,
  the display is **192.168.43.1**.
- Today's state (2026-10-21): STA on "TechUP Huntsville", house address 192.168.1.78. No BSSID lock. The avoid list
  that held the phone hotspot's BSSID (5e:dc:49:19:82:cd, the 10.57.95.x network, because it once appeared at home with
  the same SSID) was **cleared** so the display joins the phone hotspot on the road. Put it back with
  `python clients/linux/bimohub.py --host <display> --wifi "TechUP Huntsville" <pass> --avoid "5e:dc:49:19:82:cd"`.
- The hub also accepts `{"t":"wifi","mode":"sta|ap|off","ssid":..,"pass":..,"bssid":..,"avoid":".."}` (absent keys
  clear bssid/avoid) and `{"t":"wpa","cmd":"STATUS"}` (wpa_cli pass-through, reply `{"t":"wpa","rc":n,"resp":".."}`).
- Beacon: every second the display broadcasts UDP **5832** `{"name":"BIMO-DISPLAY","ip":"..","hub":5834,"mirror":5833}`.
  Phone hotspots do not relay broadcasts between clients, so `clients/linux/bimohub.py` falls back to reading
  `~/bimo/.display_host` (an address written by another helper) and then sweeping the host's non-loopback,
  non-Tailscale /24s for an open 5834 (added today, ~1 s per /24).
- WiFi throughput to the display on 2.4 GHz has been poor (0.1-0.25 MB/s); 5 GHz at home is fine. The USB NCM link
  (Linux host only) does ~29 MB/s.

## 5. Protocols

### Mirror / map port, TCP 5833 (`firmware/mirror.c`, `mirror.h`)
Two formats, auto-detected: raw MJPEG (a stream of FFD8..FFD9 JPEGs, e.g. ffmpeg `-f mjpeg tcp://display:5833`,
JPEGs must be 4:2:0) or **BMR1 framed**:
```
u8 magic[4]="BMR1"; u8 type; u8 flags; u16 reserved; u32 len (little endian); payload
client -> display:  1 JPEG frame   2 HELLO json   3 PING
display -> client:  4 TOUCH json   5 KEY json     6 ACK json   7 PONG   8 BYE json (end of session: do not reconnect)
HELLO {"name":"Pixel","role":"phone|deck|map|...","w":1080,"h":2400,"touch":true}
TOUCH {"t":"touch","x":0.42,"y":0.61,"s":1}   normalized; s 0 up, 1 down, 2 move
KEY   {"t":"key","k":"back|home|recent|volup|voldown|power"}
BYE   {"t":"bye","reason":"closed on display"}
```
Decoding is software (TJpgDec, scale 1/1..1/8 to fit), one source decoded at a time (the active one). Frames should be
**multiples of 16 px** (MCU aligned; other sizes sheared the picture), baseline 4:2:0, ideally < 150 KB. Budget: an
800x480 frame costs ~40-60 ms, 960x640 ~80-100 ms on this core, so screen mirrors run ~10-15 fps and the map 1-3 fps.
A source with role **`map`** is never listed as a screen in the MIRROR view and never auto-activated: the GPS view's MAP
mode activates it and shows it 1:1 in a 960x640 canvas (so render the map at exactly 960x640).

### Hub, TCP 5834, JSON lines (`firmware/hub.c`, `hub.h`)
```
node -> display
 {"t":"hello","name":"deckhub","role":"deck|bimo|studio|radar|phone|other","ver":"1.1"}
 {"t":"telemetry","k":"cpu","label":"CPU","v":12,"u":"%","min":0,"max":100}   or {"t":"telemetry","items":[...]}; text values allowed
 {"t":"controls","items":[{"id":"mirror","label":"MIRROR SCREEN","kind":"toggle|button|slider","v":0,"min":0,"max":100,"group":"Display","color":"accent|ok|warn|alert|info"}]}
 {"t":"state","id":"mirror","v":1}                       a control's value changed on the node
 {"t":"log","lvl":"info|warn|err","msg":".."}            {"t":"event","title":"..","msg":"..","lvl":"info|warn|alert"}  (toast + feed)
 {"t":"radar","band":"K","freq":24.150,"str":6,"dir":"front","alert":true,"speed":64,"limit":55,"mode":"highway","text":".."} / {"t":"radar","alert":false}
 {"t":"gps","src":"deck|phone","recv":"uno-q|giga|phone|fused","fix":0..3,"lat":..,"lon":..,"alt":m,"mph":..,"hdg":deg,"course":deg,"sats":n,"vis":n,"hdop":..,"acc":m,"utc":"HH:MM:SS"}
 {"t":"nav","active":true,"status":"driving","dest":"..","step":"Turn right onto ..","dist":"0.4 mi","remaining":"12 mi","eta":"18:40","where":".."}
 {"t":"view","name":"deck|mirror|cams|radar|gps|bimo|cyberdeck|studio|system"}   remote view switch (also test hooks: calibrate, snap_front/rear, dump_front/rear, blit_nn/bl, sens_hi/lo)
 {"t":"tap","x":1550,"y":690,"ms":90}                    synthetic touch in UI coordinates (tests)
 {"t":"tone","name":"notify"}   {"t":"wifi",...}   {"t":"wpa",...}   {"t":"ping"}
 {"t":"tasks","brain":"home|local|claude","online":1,"n":7,"items":[{"id":"t-1a2b3c","s":"wait|run|ask|done|fail|stop","x":"request","m":"status"}]}   the dispatcher's requests, newest first (8s)
display -> node
 {"t":"hello","name":"BIMO-DISPLAY","ver":"1.0.0"}     {"t":"ctrl","id":"mirror","v":1}     {"t":"cmd","id":"nav_go","text":"123 Main St"}     {"t":"pong"}
 {"t":"cmd","id":"dispatch_new","text":"a request"}     {"t":"cmd","id":"dispatch_act","text":"approve|deny|cancel t-1a2b3c"}   (8s)
```
Limits: 8 clients, 24 telemetry tiles and 32 controls per node, 640 JSON tokens / 12 KB per line (a 30-button
controls batch fits). Up to 6 GPS sources are kept (per node+src); "best" = freshest live fix, highest fix quality
first, or the preferred src chosen on the GPS view (AUTO/DECK/PHONE).

### Clients (`clients/`)
- `linux/bimohub.py`: library + CLI (`--status`, `--wifi SSID PASS [--bssid] [--avoid]`, `--ap`, `--view NAME`).
- `linux/deck_agent.py`: the cyberdeck's node (runs on deckhub as `~/bimo/deck_agent.py`, cron `@reboot`). Telemetry
  (CPU/RAM/load/temp, mirror state, deck window tab, GPS summary, map stream state), controls (MIRROR SCREEN, MIRROR ALL,
  GPS/RADAR/DECK VIEW, STOP NAV, MAP STREAM, ZOOM +/-/AUTO, HEADING UP, the ten deck tabs + NEXT PAGE, shortcuts), GPS
  from the Pi app's `GET /gps` (2 Hz, per receiver), directions from `GET /nav`, `nav_go` cmd -> `POST /nav/go`,
  tabs -> `POST /ui/tab`. Needs the cyberdeck app on `http://127.0.0.1:8130` (`--hub`).
- `linux/deck_map.py`: fallback map renderer (OSM tiles cached in `~/bimo/tiles`, route from `/gev/route`, destination,
  deck marker, scale bar) streamed as role `map` at 960x640. **Stands down** while `~/bimo/.map_external` names a live
  pid (the deck's own `deck-display-map` renderer writes it while connected).
- `linux/bimo-mirror.py`: screen mirror client (grim on Wayland, `--output DSI-2|all`, ffmpeg/mss elsewhere) with touch
  injection through `bimo_uinput.py` (uinput virtual touchscreen; labwc maps it to DSI-2). Exits on BYE.
- `linux/bimo_agent.py` (BIMO's Pi), `radar_agent.py`, `obs_bridge.py`: nodes for the other views.
- `android/`: the original standalone BIMO Mirror app; superseded by DeckD 2.8's "BIMO display" tool
  (AI-Cyberdeck `android/deckd/app/src/main/java/com/cyberdeck/bimo/`): BimoMirrorService (projection -> BMR1),
  BimoTouchService (accessibility), BimoHub (hub 5834, GPS from PhoneSensorsService), BimoActivity.

## 6. The display's views (`firmware/view_*.c`, shell in `ui.c`)
Rail (9 buttons, 70 px): DECK, MIRROR, CAMS, RADAR, GPS, BIMO, DECK PC, STUDIO, SYSTEM. Top bar: WiFi, USB, mirror,
nodes, radar chips, SoC temperature, clock. Toasts and a radar alert banner overlay every view.
- **DECK** (home): links, nodes, events, front camera live + rear thumbnail, BIMO quick tiles, meters, radar status, GPS line.
- **MIRROR**: source tabs (screens only), FILL/TOUCH toggles, Android keys, FULL, red **END** (BYE + close), the
  **CYBERDECK tab row** (STATS..STUDIO + PAGE>) while a deck node is on the hub: a tap sends ctrl `tab_<id>` (the agent
  POSTs `/ui/tab`, the deck window follows and reports its tab, which lights the matching button) and starts the deck
  mirror if none runs; a directions banner bottom-right while the deck navigates.
- **CAMS**: both cameras, snapshots to the SD card, rear AV takeover (fullscreen when a signal appears).
- **RADAR**: band/strength/direction from the radar node, speed (from the GPS view's source when the detector has none),
  limit, mode, history, mute/tones/test.
- **GPS** (the "NAV tab"): readout (speed, max/avg/moving, heading + cardinal, lat/lon, altitude ft, fix pill, sats/HDOP/
  accuracy, UTC, source and age, trip meter with RESET). Right side switches **MAP** (960x640 canvas showing the `map`
  source, "waiting for the cyberdeck's map" when none, directions overlay) / **DETAILS** (compass rose with needle,
  DIRECTIONS block with NAVIGATE TO text box -> `cmd nav_go` and STOP -> `ctrl nav_stop`, speed limit, SOURCES list,
  USE AUTO/DECK/PHONE, SD CARD LOG 1 Hz CSV `/mnt/sd/bimo/gps/YYYYMMDD.csv`). Config keys `gps_src`, `gps_log`, `gps_map`.
- **BIMO / DECK PC / STUDIO** (`view_hub.c`): generic node views: telemetry tiles, grouped controls, node log.
- **SYSTEM**: NETWORK (STA/AP, join with on-screen keyboard, avoid/lock), DISPLAY & BEHAVIOUR (brightness, rear takeover,
  mirror touch, radar tones, touch calibration, touch sensitivity toggle), CAMERAS (AWB/gains per camera), ABOUT & LOG.

## 7. Touch (hard-won)
GT911 config block 0x8047-0x8100 written by the app (thresholds 60/42 in "high sensitivity", 100/70 otherwise; 5 ms scan;
no first-touch filter; low-power after 15 s). This panel **never reports release**: the touch thread (100 Hz, direct i2c)
uses a 90 ms no-report timeout plus a press-edge latch so short taps register. Calibration (6-term affine, `tcal`) lives
in the config; SYSTEM has the calibrate button. Injected taps (`tap` message) go through the same path.

## 8. Known limits
- Single A7 core, software rendering and JPEG decode: keep mirrors <= 15 fps at 800x480, the map at 1-3 fps.
- 253 MB RAM, no swap; the app uses ~40 MB.
- The SoC passes 65-70 C in a warm room; a toast warns at 75 C. No fan.
- No browser, no WebGL, no video decoder used: anything "web" must be rendered elsewhere and sent as pictures.
- NOR writes need the verify-and-retry dance (see section 3). Plain `reboot` can hang; use `reboot -f` after WiFi down.
- The GT911 kernel driver is unusable; the app owns the i2c bus for touch.
- 2.4 GHz WiFi is slow on this radio; prefer 5 GHz, the display's own AP, or the USB NCM link (Linux hosts).

## 8b. 1.1.0 (2026-10-21): full-screen map, audio in, wireless updates

- **GPS view**: MAP mode fills the screen (`gps_full=1`, default): the top bar hides, the **rail stays** (`ui_fullscreen(2)`,
  rail full height), the canvas is 1448x720 at x=RAIL_W. X top-right -> the 960x640 map beside the readout, FULL back.
  `mirror_set_output` / `mirror_set_active` send the framed source an ACK `{"t":"ack","w","h"}` so the deck's renderer
  (`display_map.py`) re-modes its page to the canvas size - no letterboxing.
- **Audio in, TCP 5835** (`audio.c`): raw S16LE mono 16 kHz. Outputs = speaker (card 1) + codec line-out (card 0 = the
  car AUX on the harness; opened at 16 kHz or 48 kHz x3 if the codec refuses 16 kHz), cfg `audio_out` 0 both / 1 speaker /
  2 line-out. One client at a time, 100 ms pre-buffer, tones mixed in, idle client dropped after 60 s.
- **Update, TCP 5836** (`update.c`): `BIMOUPD1 key=.. size=.. md5=.. mode=run|install|stage [reboot=1]` + the binary.
  `run` = replace /tmp/bimo and restart (dev); `install` = also the NOR extend tail exactly like install-bimo.ps1
  (write, drop caches, md5 from /dev/mtd4, rewrite once, rewrite /etc/tc_hook count) then restart or reboot.
  Refused while `update_key` is empty in `/etc/bimo.conf`. Client: `tools/bimo-update.py` / `deploy/update-bimo.ps1`;
  key in `~/.bimo-update.key` (laptop + Pi). The Pi relays 5836 (and 5833/5834/5835) so the laptop / home PC update
  through the Pi with `--host <pi>` when they are not on the display's network.
- **Phone app** = BIMO Link (`clients/android`): mirror + media audio + sensors/GPS, direct or via the Pi.
- The firmware restarts itself after an update with a detached `sh` (`detach_sh`: setsid, fds closed); the 16 s watchdog
  is not an issue because the new binary is up within ~2 s.

## 8c. Conversation + the phone (2026-10-21, afternoon)

- **BIMO view chat**: a conversation panel above the tiles. SEND -> `{"t":"cmd","id":"bimo_chat","text"}` to the deck node
  (role `deck`, else `bimo`); the deck's `deck_agent.py` POSTs `/bimo/converse` on the cyberdeck app and sends both lines
  back as `{"t":"chat","who":"owner|bimo","text"}` (12-line ring, `hub_chat_all`). The deck answers from BIMO's brain
  (speaker "owner") or, when his Pi is out of reach, from the deck's mind wearing his personality; the reply is spoken by the
  deck's voice on the display / car, and every exchange is appended to `~/.config/cyberdeck/bimo_exchanges.jsonl` and POSTed
  to his mind's `/deck/exchange` (the dataset his model is built from; retried while offline).
- **Front camera**: software AE through the sensor subdev's private ioctl `VIDIOC_VIN_SENSOR_EXP_GAIN` (0xc01056fd, see
  camera.c); `bimo-update.py --cam` shows luma / exposure / gain / WB. Only steps while DECK or CAMS shows the front camera.
- **Phone**: DeckD 2.8 (AI-Cyberdeck `android/deckd`, package `com.cyberdeck.bimo`) replaces `clients/android`: BIMO display
  tool (mirror 5833, media audio 5835 with 3.5 mm auto-switch, GPS + sensors + controls 5834, direct or via the Pi's relay)
  and "Hey BIMO" (routing to the deck's nav, conversation through `/bimo/converse`).

## 8d. Voice conversation on the display (built 2026-10-21, to flash)

- BIMO view: **TALK** (push-to-talk) next to the text box. `voice.c` opens the codec microphone (hw:0,0, 16 kHz mono,
  `audio_mic_open`), connects to the deck node's address on TCP **5837**, sends `BMV1 rate=16000 ch=1 name=..` + raw PCM as
  it records; the take ends on STOP, ~1.2 s of silence after speech, 6 s of nothing, or 15 s. A level bar shows the mic.
- Deck: `deck_agent.py` listens on 5837, POSTs the PCM to the cyberdeck app's `/bimo/listen` (faster-whisper on the home PC
  -> `/bimo/converse`: his brain or the deck's mind as him, every exchange recorded and fed to `/deck/exchange`), and sends
  what it heard + the answer back as chat lines; the answer is spoken by the deck's voice on the display / car.
- Flash when the display is back: `~/bimo/flash-display.sh` on the Pi (staged build in `~/deck-stage/bimo-firmware/bimo`), or
  `python tools/bimo-update.py --install` from this laptop on the display's network.

## 8e. Hardware JPEG decode (2026-10-22, WORKING: 6 ms per 1136x720 frame on the display instead of ~80 ms)

The map / mirror frames are MJPEG decoded by tjpgd on the one Cortex-A7 (~80 ms per 1136x720 frame = ~4.8 fps, and the
CPU time starves audio). The V833 has a Cedar video engine (`/dev/cedar_dev`) and a G2D blitter; the stock Tina
`libVE` says "IC not support" for this chip, but the V833-specific middleware tree (lindenis-v833-softwinner,
`eyesee-mpp/middleware/sun8iw19p1/media/LIBRARY/libcedarc`, copied to `build/cedarc-sdk/mw/libcedarc`, not committed)
has prebuilt musl cores for it (libVE, libvideoengine, libawmjpegplus, libawh264). The firmware is static glibc, so
the decoder runs as a separate musl helper:

- `build/vdec/bimo-vdec.c` + `build.sh` (zig cc, `build/tc/zig`, target arm-linux-musleabihf, `time64_shim.c` for the
  device's musl 1.1): builds libcdc_base/libMemAdapter/libvdecoder from the SDK source and the helper. `--test <jpg> [n]`
  times n decodes and writes `/tmp/vdec_out.nv12`; `--serve /tmp/bimo-vdec.sock` is the production mode: unix socket,
  12-byte header `VDC1,type,len`; firmware sends FRAME(1)=jpeg bytes, gets PICTURE(10)={w,h,stride,fmt,bufId,phyY,phyC,
  crop} with the ION buffer fd attached (SCM_RIGHTS), and answers RELEASE(2)={bufId} once G2D has used it (4 in flight).
- `firmware/vdec.c`: spawns the helper from `/mnt/sd/bimo/vdec/` (LD_LIBRARY_PATH there, log `/tmp/bimo-vdec.log`),
  and `vdec_decode_to()` does G2D BITBLT_H NV12 (fmt 0x4d) -> ARGB8888 with scaling straight into a mirror output
  buffer, which `mirror.c` now allocates from ION (`disp_ion_alloc` in `main.c`, IOMMU address via cedar ioctl 0x502).
  No helper on the card = the old software path, untouched. `bimo-update.py --vdec-stat` shows helper state / frames /
  decode and blit times + the helper log.
- To test: `bash deploy/stage-vdec.sh <display ip>` (puts the 8 files + a test JPEG on the card, runs the self-test
  through the current firmware's `cmd=vdec`). If the RESULT line shows decodes with sane timing, flash the 1.1.0 build
  from this tree (`firmware/bimo`), which starts the helper at boot, and watch `--vdec-stat` + `--log`.
  Verified on the hardware (2026-10-22 morning): the V833 libVE accepts the chip; decode 2-3 ms; the G2D NV12 format is
  **0x28** (2026-10-23 correction: 0x29 decodes but swaps Cb/Cr - blue came out yellow, cyan yellow, imagery teal/green;
  proven by a Cb/Cr-swapped reference matching the output to the noise floor. 0x4d hangs the engine for its 100 ms timeout, errno 1, nothing in dmesg;
  `cfg vdec_fmt` overrides it live via `--set vdec_fmt=N`); the decoder's buffer fd (from the allocator's
  `ion_alloc_vir2fd`, added to the SDK) is imported through the firmware's own cedar handle; every G2D job runs under one
  lock with the flip rotation. The engine refuses JPEGs with 1x2 sampling on all three components (the display's own
  screenshots); the Pi's wf-recorder stream is plain 4:2:0. A failing hardware path backs off to software (3 fails ->
  30 s, 5 cycles -> until restart); `cfg vdec=0` turns it off. Helper files uploaded as `<name>.new` while it runs are
  adopted at the next start (`put` itself is now temp + rename).

### 8e.1 Colour band (2026-10-22, late morning): G2D reading the decoder's buffer directly
With G2D reading the decoder's own ION buffer, frames showed a garbled-chroma band over the top ~170 rows (luma right,
chroma from the wrong place), deterministic for a given frame, unaffected by a settle delay, by mapping the buffer per
frame through our cedar handle, or by address reuse. Synthetic NV12 from a CPU-filled buffer blits perfectly at the
same geometry. Workaround that is now the default (`cfg vdec_copy=1`): the firmware mmaps the decoder's dma-buf fd and
memcpy's the picture into its own ION staging buffer (1-2 ms for 1136x720), G2D reads that. Whole path ~8 ms/frame.
`vdec_copy=0` goes back to the direct read (clean in some sessions, banded in others; root cause not found).
Diagnostics kept: `--vdec-dump` (same frame: /tmp/src.nv12 + /tmp/dst.argb + /tmp/last.jpg), `--map-dump`,
`--g2d-test "sw= sh= dw= dh= pat= realloc="`, `--get REMOTE:LOCAL`, `--set vdec_settle=ms`.
Note for anyone testing while parked: the renderer only sends a frame when the map changes (hash dedup), so arm a
dump and wait, or restart deck-display-map on the Pi for a burst of frames.

## 8f. WHERE TO? on the full-screen map (2026-10-22)
The map column (`view_gps.c`, `side`) got a search box + GO / STOP under AHEAD: same path as the DETAILS box (cmd
`nav_go` / ctrl `nav_stop` to the deck -> `/nav/go`, `/nav/stop`). The on-screen keyboard covers the bottom 300 px, so
the box lifts to y=372 while typing and drops back when the keyboard folds (`ui_keyboard_shown`).
The Pi renderer now captures at 8 fps (`cyberdeck.yaml` display.fps); the display decodes in 6 ms, so the Pi is the limit.

## 8g. 1:1 map, no scaling (2026-10-22 afternoon)
- The display announces the GPS map canvas at boot (`view_gps_canvas`: full = 1600-152-312 = 1136x720, else 960x640),
  so the renderer's first hello/ACK already matches; before, it rendered 1600x720 (the mirror's max) then resized.
- `vdec.c` trusts nWidth x nHeight; the decoder's crop is only honoured as <16 px padding removal (it kept a stale
  960x640 crop after a resolution change, so a window of the frame was blitted and scaled: the "soft" map).
- Pi `cyberdeck.yaml` display: w 1136, h 720, fps 15, page `&fps=15`; the kiosk page hides its HUD and speed box.
- A renderer resize (DETAILS <-> full) still re-modes the headless output and restarts chromium (~2 s); both sizes
  are 1:1.
- The real cause of the soft map: the MJPEG core in the helper keeps the FIRST stream's size and never reports a
  resolution change, so after the renderer went 960x640 -> 1136x720 the pictures stayed 960x640 (`--vdec-dump` showed
  "src 960x640" for a 1136x720 JPEG). `bimo-vdec` now parses each JPEG's SOF and reopens the decoder when the size
  changes. Verified: hello 1136x720, picture 1136x720, canvas 1136x720, no scaling anywhere.

## 8h. The Pi side of a smooth map (2026-10-22 afternoon)
- The deck's own window (cyberdeck-front) loads the globe from `localhost:4173` while the page is `127.0.0.1:8130`: a
  different site for chromium, so the globe lives in its own renderer process (~680 MB) and leaving the MAP tab
  unloads it 8 s later (that process exits, the window stays at ~140 MB and never blocks). Same-process it took the
  window's thread for over a minute to tear the 3D tiles down. The kiosk renderer for the display never unloads.
- `display_map.py pause_while_streaming` (default on): the nav_background / nav_pause programs (the CSI dataset
  builder was pinning a core) yield whenever the display shows the map, not only while a route guides.
- Both chromiums have loopback debug ports (kiosk 9229 via display_map.py, window 9230 via the systemd drop-in
  `cyberdeck-front.service.d/debug-port.conf`, which also sets `--js-flags=--expose-gc`); `/tmp/cdp_eval.py PORT JS`
  on the Pi evaluates page state. WebGL is hardware (ANGLE on V3D 7.1), so the globe's ~5-6 repaints/s parked is
  the Pi's rendering budget for Google 3D tiles, not a software fallback.

## 8i. Evening touches (2026-10-22)
- Top bar reads the display's name (cfg hostname, upper-cased: NAV DISPLAY) instead of BIMO COMMAND (`ui.c`).
- AWB (`camera.c`): the per-frame gray-world estimate is only tracked slowly (3 % dead band, 1/16 of the error, at most
  2 % per frame); the old 3/4 blend flickered the colours at dusk / indoor light.
- The mouse pointer at the top-left of the map was the nested labwc's cursor on the Pi (nothing moves the headless
  seat's pointer; wf-recorder 0.5 has no cursor option). `display_map.py` now writes an all-transparent Xcursor theme to
  `~/.icons/blank` and points the private labwc at it (`environment`: XCURSOR_THEME=blank).
- GIGA deck_input 0.41 (watchdog + sender thread) is in AI-Cyberdeck with `giga/flash_deck_input.sh` for the Pi.

## 8j. The screens swapped after a Pi reboot (2026-10-22 evening)
After a cold boot the renderer's nested labwc and the desktop's labwc came up together and the sockets landed as
wayland-0 = headless, wayland-1 = the 7-inch panel. `cyberdeck-front.service` had `WAYLAND_DISPLAY=wayland-0` hard-coded
(the deck window landed on the hidden output and was streamed to the Nav display) and `display_map.py` took "the newest
socket" (the kiosk map page landed full-screen on the 7-inch panel: "only the globe, no tabs"). Both now identify the
compositor by its outputs: `front-launch.sh` picks the socket that drives a DSI/HDMI/DPI panel, `display_map.py` the one
whose only output is HEADLESS-*. The front window's debug port (9230) and `--expose-gc` moved into front-launch.sh (the
systemd drop-in is gone). Also from this boot: UNO Q `mcu_sensors` 1.0 only runs after `/opt/openocd/bin/arduino-reset.sh`
(both reflash paths now do it), nav.py holds a lost fix for 5 s, the globe camera must be "chase" in gev.json.
The UNO Q worker's boot watchdog reflashes from a PREBUILT image (`deckworker` unit: `DECK_MCU_REFLASH=... arduino-cli upload
--input-dir ~/mcu_build mcu_sensors`), not from source: keep `~/mcu_build` on the UNO Q rebuilt whenever the sketch changes
(`arduino-cli compile --jobs 2 -b arduino:zephyr:unoq --output-dir ~/mcu_build ~/cyberdeck-src/mcu_sensors`), or a crash
reboot silently reverts the MCU (2026-10-23 morning: 1.0 -> 0.8, "no satellites" on the deck).

## 8k. Corridor mode on the Pi's globe (2026-10-23)
`gods-eye-view/deck/follow.js` (fork, branch cyberdeck) + MAP SET chips (`corridor auto|on|off`, width, `see N km`, `lean|full`
detail; `nav.py` settings, carried in `/deck/pos`). What is ON: with a route guiding (or corridor "on"), the camera's far
plane drops to far_m with fog closing the distance, tiles get coarser with distance (dynamic SSE) and away from the view
centre (foveated), skipLevelOfDetail, fewer requests while moving; the embed always drops sky/sun/moon/atmosphere/HDR/FXAA/
shadows/lighting. What is PARKED (`corr.clipBox`, debug port 9229, iframe origin 4173, `/tmp/cdp_frame_eval.py`): clipping
the tiles to a box/corridor. On the Pi's chromium Cesium 1.138's clipping polygons never clip fragments (whole tiles only)
and swapping collections per rebuild stops the render loop; clipping planes in ENU/ECEF frames kept or removed the whole
scene (this tileset's clippingPlanesOriginMatrix sits at the Earth's centre). Pin it down on a desktop Cesium first.
Parked, the repaint rate is the same (~8.5/s, the page is capped at 15): the gain, if any, shows while driving.

## 8l. The colour cast was a chroma swap (2026-10-23)
Benjamin's phone mirror showed blues as yellow; the globe's CYAN marker had always shown yellow. The G2D code 0x29 chosen on
10-22 "because the dot looked yellow" swapped Cb/Cr. Fix: 0x28 (`vdec.c` default; `cfg vdec_fmt` live). The earlier
"colours are faithful" check compared channel means, which a swap barely moves; compare per pixel against a Cb/Cr-swapped
reference next time. The camera (AWB) path is separate and unaffected.

## 8m. 1.2.0: idle and smoothness pass (2026-11-21; on the display since 8p)

Goal: a smooth map / mirror and a cooler, quieter idle. Baseline = tag `pre-optimize-20261121` (the 2 Nov build, also kept as
`firmware/bimo.preopt` + `bimo.dbg.preopt`); the work is on branch `optimize-smooth-idle`.

- **The UI loop sleeps** (`main.c`). It used to wake every 2 ms and run a 4 ms LVGL timer looking for video frames: ~520 passes
  a second with nothing to do. It now blocks in `poll()` on an eventfd until the next LVGL timer is due or `ui_wake()` is
  called. The decoder (`mirror.c`), the cameras and the touch thread call `ui_wake()`, so a frame goes on screen the moment it
  is decoded (`ui_frame_poll()` in `ui.c` replaces the timer). The `prof:` log line now also prints `wakes/s`.
- **Touch**: LVGL's 16 ms pointer timer only runs while the panel is touched (and while a list is coasting); the touch thread
  wakes it on a press edge. The GT911 is polled at 100 Hz in use and for 2 s after, 40 Hz otherwise (the controller holds its
  report until read, the press edge is latched, so a tap between polls is not lost). An injected tap (hub `tap`) now ends when
  its time is up instead of waiting for the release timeout.
- **Cameras are in standby** (`camera.c` `cam_set_mode`, policy in `ui.c` `ui_set_cam_pause_for_view`). `CAM_OFF` closes the
  device (no capture interrupts, no conversion; the driver powers the sensor down). They run (`CAM_LIVE`) only while the CAMS
  view is selected or a hold is active (`ui_cam_hold(ms)`: a hub `snap_front` / `snap_rear` from another view starts the
  camera, waits 1.2 s and takes the picture; a recorder would hold them the same way). DECK no longer shows live pictures: its
  two boxes read STANDBY and a tap opens CAMS. Exception: while **rear auto-takeover** is on, the rear camera stays in
  `CAM_WATCH` (streaming, a sparse luma probe 4 times a second, no conversion) so it can see an AV signal appear; when the
  signal goes away the takeover now hands back the view it interrupted (the map), which returns the cameras to standby. Turn
  REAR AUTO off and the rear camera is fully off too. Exposure is remembered across standby.
  Fallback: `bimo-update.py --set cam_standby=0` keeps unused cameras streaming without conversion (never closed), should
  the vin driver not like being closed and reopened. `--cam` shows `mode=standby|watch|live`.
- **Camera conversion** (`convert_nv12`): the per-pixel divisions and the luma multiply come from tables. Output is bit-identical
  to the old code (320 frames of noise / ramps / colour casts / flips compared under qemu).
- **Redraw only what changed**: `lv_label_set_text` and the style setters invalidate even when nothing changed, and every
  invalidation costs a redraw plus a full-screen rotate and flip. The views now use `ui_text` / `ui_textf` / `ui_text_color` /
  `ui_border_color` / `ui_bg_color` (`ui.c`), which skip unchanged values. `ui_textf` formats with libc, so `%f` is safe in
  it (the old `lv_label_set_text_fmt` gotcha in section 2 does not apply to it). The map's side column was being rebuilt on
  every GPS message.
- **SD card off the UI thread** (`sdcard.c`): a card thread does the 1 Hz insert / remove poll, log flush and config backup,
  and writes the GPS track log lines queued with `sd_append()`. Views read a published copy of the status and never wait on
  the card.
- **Audio mixer**: a connected but silent audio client no longer makes the mixer poll every 6 ms.
- Boot log line `cpu: governor ... (available: ...)`: read it on the display before touching the governor.

Measured with `tools/emu/run_scenario.py` (the real ARM binary under `qemu-arm-static` in WSL, no hardware: software JPEG,
no cameras, no G2D; CPU % is the emulator's and only comparable old vs new, the wake counts are exact). The full-screen
map dump is pixel-identical between the two builds; the other views differ only in the clock, live numbers and the STANDBY pills:

| | old (2 Nov) | 1.2.0 |
|---|---|---|
| UI loop passes per second, idle | 523 | 33 |
| process wake-ups per second, idle on DECK | 650 | ~95 |
| CPU, idle on DECK (emulated) | 1.6 % | 0.4 % |
| CPU, full-screen map with a still source (emulated) | 1.4 % | 0.4 % |
| map stream, 340 frames sent at 10 fps: screen updates in the two 30 s windows around it | 492 | 492 |

Not verified, needs the display: real temperatures and CPU, the camera driver's close / reopen (see `cam_standby`), the rear
signal watch running without the front camera streaming, `poll()` on the capture nodes (falls back to blocking reads and
logs it), frame pacing through the hardware decoder and G2D.
Looked at and left alone: rotating only the dirty rows (the map and the mirror repaint most of the screen anyway, and the
G2D job sleeps rather than burns CPU), LVGL's NEON blend code (`LV_USE_DRAW_SW_ASM`: needs eyes on the panel), and G2D
for the camera pictures (they are only on screen in CAMS now).

Caution with the emulator's CPU figure while frames are decoding: it depends on where the linker happens to put the
decode loop. The 1.4.0 build first measured 29 % for the map stream against 18 % for 1.3.0, with the decode code
byte-identical; relinked with 620 bytes of padding in front it measured 18 % again (a hot loop straddling a 4 KB page
costs qemu a block lookup per pass, which the real CPU does not pay). Compare wake-ups and frames shown, not that number.

To rerun the emulator scenario (WSL distro with `qemu-arm-static`, as an unprivileged user; it only writes under /tmp):
`python tools/emu/make_frames.py <frames dir>` (needs Pillow), then in WSL
`python3 tools/emu/run_scenario.py firmware/bimo new <frames dir> <out dir>`.

## 8n. 1.3.0: a home screen and a rail for driving (2026-11-21; on the display since 8p)

Asked for: a dashboard and a way of selecting things that are comfortable for someone who drives a lot and mostly wants the
map. Checked the same way as 8m (the ARM binary under qemu, `tools/emu/drive_ui.py` taps every new target and dumps the
screens); how it feels under a real finger is still to be judged on the panel.

- **Rail** (`ui.c`): five buttons instead of nine, HOME / MAP / MIRROR / CAMS / RADAR, sharing the rail's height (about
  126 px each, 137 in the full-screen map; they were 70). BIMO, DECK PC, STUDIO and SYSTEM open from the HOME tiles and
  light no rail button; HOME is the way back. `RAIL[]` in `ui.c` is the list.
- **Selection on touch-down**: rail buttons and HOME tiles act when the finger lands (`LV_EVENT_PRESSED`), not when it
  lifts. This panel only reports a release by a 90 ms timeout and a finger on a moving dash does not lift cleanly.
  `ui_tap_done()` then tells LVGL to ignore the rest of that touch, so it cannot land on whatever the new view put under
  the finger. Buttons inside the views (GO, STOP, END...) still act on release. Optional tick from the speaker on a
  selection: SYSTEM > DISPLAY & BEHAVIOUR switch, or `--set ui_click=1` (off by default: not heard on the car's AUX yet).
- **HOME** (`view_deck.c`, still view index `V_DECK`, log name DECK):
  - NAVIGATE tile, 680x316: speed (red over the limit) and limit, the distance to the next turn in the largest type, the
    turn, destination / remaining / ETA. A touch opens the map.
  - Six place buttons (favorites, recent lookups, PLACES): see 8o, which replaced the four GO TO buttons of this version.
  - A 174x318 tile per other view with its state in a few lines (mirror source and fps, cameras standby, radar armed /
    ALERT, the nodes' first telemetry, SoC temperature and address).
  - STATUS tile: the former dashboard (links, nodes, events, camera boxes, meters), unchanged, as a second page.
    Selecting HOME always returns to the drive page.
- **Full-screen map column** (`view_gps.c`): GO / STOP 62 px tall (were 44), MUTE / VOL - / VOL + / mode 64 px (were 42),
  the close button 72x60 (was 44x36); "ahead" rows cut from six to four to make the room. The WHERE TO? box lifts fully
  clear of the keyboard.
- A toast no longer swallows a touch meant for what is under it.
- Montserrat 48 was added for the speed and the icons and taken out again in 8p (it does not fit the flash slot).
- `CONTENT_W` is 1424, not the 1464 its comment claimed.

**Android Auto on the display itself** (asked 2026-11-21): not attempted. What it would take: the head-unit side of the
Android Auto protocol (framed channels of protobuf messages inside TLS, the phone only accepts a head-unit certificate
from Google's chain: the open-source head units use one that circulates, there is no sanctioned way to get one for a
home-built unit), a transport the phone accepts (USB with the display as host, which this board's port is not set up for:
it is the adb / NCM gadget; or wireless, which bootstraps over Bluetooth that this firmware does not use; or the phone's
developer "head unit server" over Wi-Fi), H.264 at 30 fps (the decoder helper can do that part), audio and touch back.
The firmware has no TLS or protobuf code, and none of it can be exercised without the phone and the display on the bench.
The route already built does the same job without Google's handshake: DeckD's "BIMO display" tool mirrors the phone as
H.264 with touch back, media audio and GPS, and the display takes it full screen like a head unit (8c, commit b3bb9ff).

## 8o. 1.4.0: favorites, recent lookups, a front camera switch (2026-11-21; on the display since 8p)

- **Places** (`view_gps.c` holds the lists, `view_deck.c` shows them). Two lists of up to six texts each in `/etc/bimo.conf`
  (so they are in the SD config backup too): `nav_recent0..5`, the last destinations sent from the display, newest first
  (`view_gps_go()` adds them, from any GO box or button), and `nav_fav0..5`, saved favorites. A place is the text as it was
  typed, handed back to the deck's `nav_go` unchanged. Routes started on the deck or the phone are not recorded.
  - HOME now has six place buttons under NAVIGATE: FAVORITE x3 (the first three saved), RECENT x2 (the newest lookups
    that are not already among those favorites), and PLACES. One touch routes and opens the map. An empty FAVORITE opens
    PLACES, an empty RECENT opens the keyboard.
  - PLACES page (third page of HOME): every favorite and lookup as an 88 px row (touch = go), NEW DESTINATION, and EDIT.
    With EDIT on, rows do not start a route; favorites show REMOVE and lookups show SAVE (to favorites; six at most).
    Selecting HOME on the rail leaves the page and switches EDIT off.
  - STOP ROUTE moved into the NAVIGATE tile (shown while a route runs, acts on release).
- **Front camera switch**. Since 1.2.0 the front camera is already closed whenever CAMS is not the selected view, HOME
  included (8m). New: cfg `front_cam` (default 1). The FRONT CAM button in CAMS, the switch in SYSTEM > DISPLAY &
  BEHAVIOUR, or `--set front_cam=0` turn it off altogether: it then stays closed in CAMS too (its thumbnail reads OFF,
  the big picture moves to the rear camera, HOME's CAMS tile says "front: off", a front snapshot is refused with a toast).
  The rear camera and its auto-takeover are not affected.
- **CAMS panel**: its buttons were 32 px tall and SNAPSHOT TO SD was cut off below the panel's edge. Now two readout lines
  and five 101x62 buttons (GRID, REAR AUTO, FULL, SNAPSHOT, FRONT CAM).
- `tools/emu/drive_ui.py` walks all of it (favorite, recent, PLACES rows, EDIT / SAVE / REMOVE, FRONT CAM) and checks the
  commands that reach the deck node and what lands in the config file.

## 8p. 1.4.0 on the display: flashed 2026-11-21, and what the hardware said first

**Flashed to NOR and booted from it** (`--install --reboot`, 249 blocks, md5 78989446..., the usual first-verify mismatch and
one rewrite). Everything in 8m-8o is now running on the display. Measured there with the same commands before and after
(`/proc/stat`, `/proc/self/stat`, `thermal_zone0`, 60 s windows, room temperature, parked):

| | 1.1.0 (2 Nov build) | 1.4.0 |
|---|---|---|
| home screen: CPU of the whole board | 99.4 % (front camera converted and redrawn at 26 fps) | 1.5-1.7 % |
| home screen: UI loop passes / screen flips per 30 s | 9270 / 778 | ~990 (33 a second) / ~60 |
| GPS map view, map parked (0.1-0.3 fps): CPU | 4.5 % (15500 loop passes per 30 s) | 2.0 % (980) |
| SoC temperature after a few minutes on the home screen | 49 C | 44-45 C |
| map frame, hardware path | decode 8 ms, G2D 3 ms | decode 7-10 ms, G2D 3-4 ms |
| CAMS view, both cameras live | (the same work the old home screen did) | 100 % CPU: conversion + three canvases is all this core has |

A 105-frame burst of 1136x720 test frames at 13 fps was shown frame for frame (the relay cut the connection after 8 s,
see below). The kernel offers only the `performance` governor at 1.2 GHz, so there is nothing to tune there.
Not judged: how the touch-down selection and the bigger targets feel under a real finger, and a moving map.

What only the hardware could show, and what was done about it:

- **The flash slot is 1 MB exactly** (`update.c MAX_BIN`, 256 blocks at the end of the extend partition) and the 2 Nov
  build already filled it to within 1.4 KB. 1.2.0-1.4.0 as built in 8m-8o were 1.05-1.16 MB: the old firmware's updater
  refused them (the upload is cut while still sending, which shows as a connection abort in `bimo-update.py`).
  Now 1,018,492 bytes: Montserrat 48 is gone again (`F_HUGE` = the 40 px font, -100 KB) and LVGL's software renderer is
  built without the pixel formats nothing here draws to (RGB565, RGB565A8, L8, AL88, I1: -45 KB; RGB888 has to stay, the
  XRGB8888 path uses it; screenshots under qemu were pixel-identical before and after). `build.sh` now fails when the
  binary is over the slot. **About 30 KB are left for everything that comes next.**
- **Starting and stopping the two capture devices at the same moment can stop the kernel dead.** With cameras now closed
  outside CAMS (8m) the two capture threads closed `/dev/video0` and `/dev/video1` 13 ms apart on leaving the view; on the
  ~58th such cycle the log ends there and the watchdog reset the board 16 s later; earlier, on the 3rd cycle, the rear
  device would not start again. `camera.c` now does device start (open..STREAMON) and stop (STREAMOFF..close) for one
  camera at a time with 250 ms between two such operations (`cam_dev_lock`): 131 open / close cycles of both cameras
  since, no failure. A failed start is now logged with the step and errno (`cam ...: STREAMON failed ...`). The kernel
  log confirms the point of standby: `[tp9950]CSI_SUBDEV_PWR_OFF!` on each close. If a camera ever misbehaves again,
  `--set cam_standby=0` keeps them open (no conversion, so the CPU saving stays).
- **A restart of the app no longer reloads the Wi-Fi driver.** One trial restart ended in a watchdog reset about 16 s after
  it began (no log survived, see the next point; either the driver reload or a camera thread stuck in the kernel keeping
  `/dev/watchdog0` open). `net.c` now keeps a station link that is already associated to the configured network with an
  address (`wifi: kept the link that was up`): an update or RESTART no longer drops the network for ten seconds, and
  nodes are back within a second. Eight restarts in a row since, all clean. A cold boot still brings Wi-Fi up from
  scratch (13 s to the first node).
- **The per-boot log on the SD card never held more than its first lines**: `sd_log_line()` existed and nothing called it.
  `blog()` now writes every line to it, and the card thread syncs the file (every 200 ms in the first 30 s, then every
  second), so `/mnt/sd/bimo/logs/bimo_NNNN.log` is what to read after a reset: that is how the camera hang was found.
  The crash handler also copies its report to `/mnt/sd/bimo/logs/crash_last.txt`.
- `bimo-update.py --shot file.png`: what the display shows right now (firmware `cmd=shot`), no adb needed.

How the display is reached at home now: it joins the cyberdeck's `BIMO-NAV` network (10.88.0.10; the Pi routes to it
through 192.168.77.2) and the Pi relays 5833-5836 on its own home-Wi-Fi address. The relay closes a connection after
about 8 s and sometimes resets one, so anything long (an install, a stream test, a stress loop) is better run on the Pi
itself: `python3 bimo-update.py --host 10.88.0.10 --install --reboot <binary>`.

Seen and left alone: the front camera's auto-exposure hunts in this light (luma 31 at exposure 18000 / gain 18, then 190,
then back; it was doing that under 1.1.0 too), and USB NCM to whatever Windows host the display is plugged into still
logs "Wrong NDP SIGN".

## 8q. 1.4.1 + deck side: a sharp map, true colours, the last known position (2026-11-22; flashed)

Benjamin: "when the map pulls up it looks a little fuzzy and some of the colour scheme", keep the GPS pin at the last known
location, and a destination typed without a fix should show the whole route until the GPS locks. Most of this is on the
cyberdeck, not in the display. **The deployed files on deckhub are the source of truth** (the copies in `D:\salavage\AI-Cyberdeck`
and `D:\salavage\gods-eye-view` are older); what changed there is kept as diffs in `docs/deck-side-20261122/`, and every changed
file on the Pi has a `*.bak-<what>-1122` copy beside it.

What the display's map really is: `display_map.py` (service `deck-display-map`) loads `http://127.0.0.1:8130/?kiosk=map&...&engine=maplibre`,
so the picture is **`~/cyberdeck/deckmap/deckmap.html` (MapLibre, 2D satellite)**, not the Cesium globe. `deck/follow.js` only
matters when `engine=maplibre` is taken off the page URL. The live config is `~/.config/cyberdeck/config.yaml` (`display:`),
not `~/cyberdeck/cyberdeck.yaml`.

**Why it was fuzzy (measured, not guessed):**
- `wf-recorder -p qscale=N` does nothing. 6, 3, 2 and no option give the same stream: ffmpeg's mjpeg encoder ran on its default
  bitrate and settled at ~37 KB a frame however detailed the picture (the first frames are sharp, then it sinks). `display_map.py`
  now passes `qmin=N qmax=N`, which is honoured (1136x720 satellite: N=7 110 KB, 5 145 KB, 3 212 KB, 2 280 KB). `wf_qscale: 5`,
  `max_kb: 200`. Sharpness on the panel (mean luma gradient) went 14.9 -> 19.8 of 20.9 rendered; decode 13 -> 27 ms a frame,
  at most ~2.5 frames/s on the 2D map.
- A picture that stands still makes wf-recorder emit nothing at all, so the "3 s keepalive" never ran. Now, 1.2 s after the last
  recorder frame, the output is captured with grim and sent once per change as a q90 still (<= 320 KB, PSNR 37 dB end to end),
  and every 10 s after that. This also fixes a frame of the wrong size being left on the display after the output was re-moded.
- `deckmap.html`: `SAT_TILE_PX = 181` (was 256) makes MapLibre fetch one tile level deeper sooner, so the imagery is never
  enlarged at the middle of the view (about twice the tiles; `?tilepx=256` on `/deckmap` = old behaviour).

**Why the colours were off:** fitted from a `--vdec-dump` (src.nv12 -> dst.argb), the video engine + G2D convert as
**limited-range BT.709** (R = 1.167 Y + 1.75 Cr - 19.7, G = 1.162 Y - 0.21 Cb - 0.526 Cr, B = 1.162 Y + 2.076 Cb), while a JPEG
is full-range BT.601: blacks crushed, ~16 % more contrast and saturation, greens shifted. Nothing in the G2D job selects another
matrix, so the deck now sends what the display expects: `display.yuv: bt709-tv` (default) =
`wf-recorder -x yuv420p -p strict=unofficial -F scale=out_color_matrix=bt709:out_range=tv`, and the grim stills are converted
to that YCbCr by hand (numpy) and saved as YCbCr. End to end, block means: panel = 0.995..1.000 x rendered, offset -0.5..-2.
`display.yuv: jpeg` gives the old standard-JPEG colour. Phone mirroring (H.264, already limited range) is untouched.
The display's software JPEG fallback (no video engine) would show these frames slightly washed out.

**The last known position and the route overview:**
- `nav.py`: every fix is remembered (`~/.config/cyberdeck/last_fix.json`, written at most every 20 s moving / 5 min parked,
  loaded at start). `/gev/pos` without a fix carries `last: {lat, lon, heading, age_s}` and `route_provisional`. `go()` looks the
  place up near the last known position and plans a **provisional** route from it (status "waiting for GPS", step text
  "Route from the last known position", eta = the drive time); `tick()` plans the real route on the first fix.
  `/gev/route` adds `dest_lat`, `dest_lon`, `provisional`. The file was seeded once from the start of the 2 Nov route (the newest
  position the deck had on record); the next real fix replaces it.
- `geocode()`: a chain name ("Publix") came back from Nominatim as a handful of matches anywhere in the country and the nearest
  was 470 km away. When the nearest is over 60 km off, Photon (which is told the position) is asked too and the nearer wins.
- `deckmap.html`: no fix = the pin stays where the deck last was, grey, "last known position", the view parked over it (north up,
  straight down, zoom 15.5), pill "NO GPS FIX" (top left on the kiosk: the display's close button covers the top right).
  The pin is no longer drawn at the map's built-in start point when there has never been a fix. Provisional route + no fix =
  the whole route with `fitBounds`, a red destination marker, pill "ROUTE OVERVIEW - waiting for GPS"; the first fix hands the
  camera back to the chase view. A fix lost on the way keeps the view where it was (tunnel) and only greys the pin.
- `follow.js` (Cesium) has the same behaviour, checked by taking `engine=maplibre` off the page for a few minutes, plus
  `?rs=` now only applies while moving (`?rs_still=`, default 1, when standing). In chase / top mode the camera is held over the
  pin without a fix (a posted view used to carry it off); `free` leaves it alone. Not changed: the globe page re-renders at
  12 fps while parked without a fix, with the old script too.
- `display_map.py`: the frozen-page watchdog (chromium restart after 45 s without change) no longer counts a route that is
  waiting for GPS as "guiding".

**Display firmware 1.4.1** (`mirror.c`, `view_deck.c`; 1,022,588 bytes, flashed from deckhub, `PONG ver=1.4.1`):
- The newest JPEG frame that arrives while its source is not on screen is kept (not decoded: the idle display stays idle) and
  decoded the moment the view opens (`show_held()`, <= 512 KB a source, one decode lock shared with the H.264 path). The MAP view
  used to open on the picture it had decoded the time before.
- `mirror_announce_output()` no longer tells the map renderer the MIRROR view's canvas: MAP -> MIRROR re-moded the deck's page to
  1424x544 and back (two reloads).
- HOME's NAVIGATE tile says "Waiting for GPS" instead of "On route" for a provisional route.
- Measured after: HOME 1.3 % CPU, MAP at rest 1.1 %, 46 C.

Not done / to watch on the road: the first real fix after a provisional route (replan + hand-over to the chase view) was only
exercised by reading the code, there was no fix indoors; 145 KB frames while driving are ~3 Mbit/s on BIMO-NAV, drop to
`wf_qscale: 7` if the audio stutters; `~/bimo/bimo-update.py` on the Pi is still the old tool (no `--shot`).

## 8r. 1.4.2: touches that were cut in two, a lighter-touch level, SPEAK an address (2026-11-24; flashed the same day)

Benjamin: "the touch seems to not work intermittently; certain numbers and letters are harder to press and you have to
re-press until it registers - verify the firmware is reading the light touches", and "navigate by speaking the address".
He was driving (the deck had a fix at 71 mph) when it was ready, so it waited; he then said to flash it ("I'm not
currently using it") and it was trial-run and flashed from deckhub with the car still at 70 mph: `PONG ver=1.4.2
size=1028096`, md5 b08d785a7aa269a50657aea6cde3cc27. The deck side of SPEAK is deployed (diffs in
`docs/deck-side-20261124/`, `*.bak-speak-1124` and `*.bak-repair-1124` beside the files on the Pi).

**On the real display (trial run, then from flash):**
- Bus: a 1-byte status read takes 0.38 ms, 16 bytes 1.1 ms, so the 3 ms poll is cheap. HOME idle 1.5 % CPU as before.
- The scripted reports (tap, quiet spell, lost lift, dropout, double tap) gave the same touches as in the emulator.
- **Real touches (somebody used the panel during the trial, HIGH level 60 / 42): every tap was one touch and did what it was
  aimed at, but the chip reports a resting finger only every 30-70 ms, not every scan (6 reports in 194 ms, 3 in 63 ms, 5 in
  195 ms with a 93 ms gap; contact size 12-23), and four of six lifts still came by "no reports".** So the model above is
  only half right: the lift reports are not lost to slow polling, the chip sends few reports for these touches at all. The
  finger is barely over the threshold - which is what "light touches are hard" is. The old 90 ms rule sat inside the normal
  spread of those gaps; 170 ms is outside everything seen (longest 106 ms).
- That is the case for the LIGHTEST level (42 / 29). It was switched on during the trial and ran 190 s at 70 mph with
  nobody touching: no phantom touch. **It is left ON** (`touch_hi_sens=2`); SYSTEM > TOUCH turns it back. No real touches
  have been logged at that level yet: the first thing to read after a drive is `--log 400 | grep "touch: #"` - reports per
  touch should now be close to one per 10 ms, and stray short touches where nobody pressed would be the sign to go back to HIGH.
- Why the profile was rewritten on every boot: the chip comes up with the scan byte back at 0x0f (20 ms) while the thresholds
  persist ("chip has touch 42 leave 29 ... scan 0x0f ..., want ... 0x05"). So the write at boot is needed; it is not a fault.
- One risk taken knowingly: a double tap on one key whose lift report does not come and whose second tap lands within
  170 ms of the first tap's last report is read as one touch. At the report rate seen at HIGH that could cost a double
  letter typed fast; denser reports at LIGHTEST should bring the lift reports back. Watch "ll", "ee", "00" in the log.
- SPEAK was used for real during the trial (8.6 s take at 70 mph): microphone -> deck -> Whisper -> lookup all worked, and
  Whisper wrote one word of the street's kind wrong ("...way" misheard), so the lookup found nothing and the toast said so.
  The fuzzy lookup service (Photon) is no help: it answers such text with places three states away. Added on the deck:
  `nav.spoken_repair()` - after a failed lookup, a word within two letters of a street word (and with its ending) is made
  that word and the lookup is tried once more. Deployed to the files; **it loads at the deck app's next start** (the app
  was not restarted while he drove).
- Still to do for SPEAK: the PC's speech-to-text (`D:\BiMo\tts\stt_server.py`, faster-whisper small.en, beam 1) primes
  Whisper with BiMo's robot vocabulary for every take. An address take wants its own prompt (street words, the towns
  around) and a wider beam; that is a change to BiMo's server and a restart of it, not made without asking.

**What the display's own logs said** (8 boots, 100 logged touches, `/mnt/sd/bimo/logs`):
- 13 of 100 touches were cut in two: "release by timeout", then a new press 18-38 ms later at exactly the same raw
  coordinates. The chip goes quiet for ~110-130 ms shortly after a touch-down, about one touch in eight, and the rule
  "no report for 90 ms = released" ended the touch there. To the UI that is a second tap: a letter typed twice, and for the
  keys that act on release (SHIFT, 1#, ABC, backspace, enter) the mode switched and switched straight back - "it did not
  register". On HOME / the rail the second tap landed on whatever the new view put under the finger.
- Half of all releases (50 of 98) came by that timeout, not by the chip's "no fingers" report. The report register is polled:
  a scan whose result finds the last report still unread is dropped, and at a 5 ms scan and a 10 ms poll that was every
  second one, lift reports included.
- No I2C errors and no slow reads in any boot. The thresholds really were the HIGH profile (touch 60 / leave 42; factory
  100 / 70), so "light touches" were being read as far as the chip's settings go.
- The log line "sensitivity HIGH" on every boot means the profile is rewritten into the chip each start although it was
  read back as already set; 1.4.2 logs which byte differs ("touch: chip has ... want ...") so that can be settled.

**What 1.4.2 does (main.c touch_thread / touch_read):**
- A touch ends 45 ms after a "no fingers" report (if the finger is back near the same spot inside that time it is the same
  touch: a light finger drops out for a scan or two), or after 170 ms without any report. The quiet spell no longer splits it.
- Scan 10 ms (was 5), and while a finger is down the status byte alone is polled every 3 ms, so each scan finds its last
  report read and the lift report gets through.
- Two points are read: a second finger coming down while the first is still on the glass (two thumbs) is a press of its
  own at once; before, it was ignored until the first finger lifted.
- A new touch that begins while LVGL still holds the last one is delivered as RELEASED then PRESSED in one read.
- Scroll threshold 10 -> 24 px: a tap that slid a few pixels on a list was taken for a scroll and its click dropped.
- One log line per touch (first 400 per boot): duration, reports, longest gap, contact size, how it ended, time since the
  last touch. "It did not take my press" can now be looked up: `bimo-update.py --log 200 | grep "touch: #"`.
- SYSTEM > TOUCH has a second switch, "Lightest touch" = 42 % of the factory thresholds (42 / 29). `touch_hi_sens` is now
  0 / 1 / 2. It is OFF: it could not be watched for phantom touches with nobody at the panel, which is the test it needs
  before it is left on in a car. Hub hook: view name `sens_max` (`sens_hi`, `sens_lo`).
- The keyboard's tick (and ENTER) on a destination box starts the route. GO sits under the keyboard while it is up; it used
  to take two more presses.
- Not changed: the chip's low-power scan after 15 s without a touch (0x8055; there is no documented "never"). The first tap
  after a long pause still meets a slower scan; the per-touch log shows the time since the last touch, so it can be judged.

**Checked in the emulator first** (`tools/emu/touch_sim.py`, new hub message `{"t":"tsim","s":"ms,fingers,id,x,y;..."}` = scripted
chip reports through the real touch thread): tap, quiet spell, lost lift, dropout, double tap on one spot, second finger,
lost lift + tap elsewhere; then typed on the on-screen keyboard and read back from the `nav_go` command: "hello" clean,
"hello" with a quiet spell + lost lift + dropout, two thumbs ("as"), 1# toggling once. 11 of 11, and `drive_ui.py` still
passes. The real chip: see "On the real display" above.

**SPEAK (a destination read aloud):**
- Display: `voice_start_for(ip, "nav")` = the existing microphone take (voice.c, TCP 5837) with ` for=nav` in the header and
  1.8 s of silence to end it (an address is read with pauses). SPEAK buttons: HOME's NAVIGATE tile (where STOP ROUTE shows
  while a route runs), the map column (SPEAK | GO | STOP) and DETAILS. A second press ends the take early. The label follows
  it (LISTENING / HEARING / FINDING). The answer is a new hub message `{"t":"heard","for":"nav","ok":..,"text":..,"msg":..}`:
  the text goes into both WHERE TO? boxes and the recent places, the message into a toast.
- Deck: `deck_agent.py` sends a `for=nav` take to the cyberdeck app's new `POST /nav/listen` (raw PCM) ->
  `voice.transcribe()` (the home PC's Whisper over Tailscale, as BIMO uses) -> `nav.spoken_destination()` -> `nav.go()`.
  `spoken_destination` takes off "navigate to / take me to / the address", a closing full stop, joins a house number read
  digit by digit ("one two three four Main Street", "1 2 3 4 ..", "1,234 ..") and refuses what Whisper invents from
  silence ("Thank you.", "[BLANK_AUDIO]"). Checked end to end on the deck with a synthesized voice through port 5837:
  "Navigate to One Tranquility Base, Huntsville, Alabama." -> a route to Tranquility Base, Huntsville. The display's own
  microphone path into it is the part that waits for 1.4.2.
- It needs the PC's speech-to-text reachable from the car (phone hotspot + Tailscale), like BIMO's voice. Without it the
  toast says it could not hear.

## 8s. 1.5.0: DISPATCH on the rail, the mirror opens by itself (2026-11-28; flashed the same day, deck side live: see the end of this section)

Asked for: the cyberdeck's dispatcher (requests in plain words, done by the home PC's model or the deck's own) from the
driver's seat, in MIRROR's place on the rail; mirroring is started on the cyberdeck now. The car was being driven, so
nothing was sent to the display or the deck: this is the firmware half, checked under qemu only.

**Rail** (`RAIL[]` in `ui.c`): HOME / MAP / **DISPATCH** / CAMS / RADAR. New view index `V_DISPATCH` (last before
`V_COUNT`), hub view name `dispatch`, icon `LV_SYMBOL_LIST` (already in the built fonts), file `firmware/view_dispatch.c`.

**How the mirror view is reached now** (`V_MIRROR` / `view_mirror.c` are unchanged apart from this):
- by itself: `view_mirror_slow()` (1 Hz, every view) already did the phone takeover; it now also opens MIRROR when any
  other screen source (role not `phone`, not `map`: the deck's `bimo-mirror.py` says `deck`, raw MJPEG is `stream`) has
  sent its **first frame**, in the normal layout: toolbar (FILL / TOUCH / keys / FULL / END), the CYBERDECK tab row, the
  rail. When the last such source has gone, the view it interrupted comes back. A source counts from its first frame
  because before its hello it has no role, and the map renderer reconnecting must not be taken for a screen. It does not
  open over the rear camera's full-screen takeover: it waits until that has handed the screen back.
- hub `{"t":"view","name":"mirror"}` (as before), and HOME's MIRROR tile (as before).
- Leaving: any rail button (no rail button is lit in MIRROR), or END (closes the session, the old view returns). Leaving
  by hand is respected: the view is not taken again until a source connects anew, and its end then changes nothing.
- One thing to know: a deck mirror that is already streaming when the display boots opens MIRROR about a second after
  the UI is up (the phone's mirror always did).

**Hub: `tasks`** (deck node -> display, `hub.c` / `hub.h`, parsed like `road`: one fixed struct under the mutex and a counter):
```
{"t":"tasks","brain":"home","online":1,"n":7,"items":[{"id":"t-1a2b3c","s":"run","x":"text the other radio that I am late","m":"lora_send ..."}, ...]}
```
Newest first, the first 6 items are kept (`HUB_TASKS_N`; the view shows 5), `id` <= 11 chars, `s` = wait | run | ask | done |
fail | stop, `x` the request (63 chars kept), `m` the latest status or the result (119 kept), `brain` <= 11 chars, `n` the
deck's total. Each message replaces the last. `hub_tasks(&t)`, `hub_tasks_gen()` (0 = none ever arrived). Six full items
are ~70 tokens and ~1.5 KB, far inside the 640 token / 12 KB line limits.

**Display -> deck** (to the `deck` role node, the existing `cmd` shape):
```
{"t":"cmd","id":"dispatch_new","text":"call home"}                 a new request (up to 255 bytes; hub_send_cmd's buffer grew from 256 to 640)
{"t":"cmd","id":"dispatch_act","text":"approve t-1a2b3c"}          also "deny <id>", "cancel <id>"
```
**Voice**: SPEAK starts `voice_start_for(ip, "dispatch")` (header ` for=dispatch`, 1.8 s of silence ends it, 15 s at most).
The deck is expected to transcribe it and answer `{"t":"heard","for":"dispatch","text":".."}`: the text goes into the
request box and stays there, **nothing is sent until SEND is pressed**. An empty `text` shows `msg` (or "I could not make
that out") as a toast. `hub_heard_t.text` grew from 96 to 256 bytes for it. The button reads LISTENING / HEARING /
WRITING; a second press ends the take. The voice state is one for the whole display: `view_dispatch_speaking()` and
`view_gps_speaking()` make each SPEAK refuse ("the microphone is busy") while the other's take is running or waiting for
its answer, and each only accepts a `heard` with its own `for`.

**The view** (content area 1424x648):
- Left 780 px: DISPATCH + who is working: **HOME MODEL** (`online` 1), **ON-DECK MODEL** (`brain` "local", checked first),
  **NO DISPATCHER** (no deck node on the hub, or no `tasks` message since boot), and a fourth this build adds for the case
  the first three leave open: **DISPATCHER OFFLINE** (`online` 0 and `brain` not "local"). Right of it the deck's total
  ("7 TASKS"). Five rows of 88 px (pitch 100): a state pill (WAIT blue, RUN amber, ASK red, DONE green, FAIL red, STOP
  grey), the request (28 px type), `m` under it (20 px). A touch-down selects a row (amber border); an unselected row that
  is asking has a red border.
- Right 628 px: the request box (three lines, 255 chars), SPEAK and SEND (72 px tall) - all of it above the keyboard,
  which covers the bottom 300 px, so nothing has to lift. Under them the selected request: state + id, the request, `m`
  wrapped in 28 px type, and APPROVE + DENY (state ask) and CANCEL (wait, run, ask), each 191x72, always in the same place.
- Nothing selected = the newest request. A request that **starts** asking selects itself (one that was already asking in
  the message before does not take the selection back). After APPROVE / DENY / CANCEL that request's buttons are away
  until the next `tasks` message or 4 s, so a doubled touch cannot send it twice.
- The keyboard's tick only folds the keyboard (in WHERE TO? it starts the route): a request is acted on by somebody
  else's hands, so it goes out on SEND alone. ENTER makes a new line in the box; SEND turns line breaks into spaces.
- No timer of its own; it redraws when the `tasks` counter, the deck's presence or the selection changes.
  `hub_client_by_role(role, NULL)` now just answers whether there is one (no 11 KB copy on every hub message).
- `target()` of `view_deck.c` moved to `ui.c` as `ui_target()` (the rows use it).

**Size**: `firmware/bimo` 1,030,788 bytes, **17,788 to spare** (1.4.2: 1,026,684). The file grows in steps of 4,096 (the
linker page-aligns the end of the read-only data): this build is 20 bytes of code under the next step, so the honest
figure for what comes next is about 13.7 KB (md5 of this build: f5515a3c4b878d8e93402aeb5b9d3000). `view_dispatch.c` is compiled `-Os` (a pragma in the file) for that reason.

**Checked under qemu** (`tools/emu/dispatch_ui.py <binary> <label> <frames dir> <out dir>`, 23 checks, all pass; screenshots
1600x720 in `tools/emu/out/`): the rail's third button opens DISPATCH; a deck node without a `tasks` message reads NO
DISPATCHER; four requests with the second asking: it is selected, APPROVE gives `{"t":"cmd","id":"dispatch_act","text":"approve t-1a2b3c"}`,
a second touch gives nothing; reported running: no APPROVE, CANCEL gives `cancel t-1a2b3c`; a new asking request: DENY
gives `deny t-c0ffee`; a touched row: CANCEL gives `cancel t-77aa01`; a finished one offers nothing; "call home" typed on
the keyboard with the box and SEND above it: `{"t":"cmd","id":"dispatch_new","text":"call home"}`; an empty box sends
nothing; hub `view` "mirror", HOME's tile, a `deck` stream starting (MIRROR opens, DISPATCH comes back when it ends),
a `map` source (nothing happens), leaving by hand, a camera shown full screen (the mirror waits, then opens). `drive_ui.py`
(its rail check now expects DISPATCH) and `touch_sim.py` still pass on the same binary.

**Not checked / not done (as built; what the flash settled is under "On the display" below):**
- Touch feel, the type sizes at arm's length, the red borders in daylight.
- **SPEAK into the box**: qemu has no microphone, so only the refusal ("microphone would not open") was seen. The path
  from a real take to the text in the box, and the two SPEAKs keeping out of each other's way, are read from the code only.
- A request that starts asking while another view is showing makes no sound and no toast here; if the driver should
  hear about it, the deck can send an `event` (toast + tone) with it.
- Text the fonts do not have (anything outside ASCII: the built fonts are ASCII + the symbols) shows as missing glyphs;
  the deck should send plain ASCII in `x` and `m`.

**On the display (2026-11-28, later the same day).** Benjamin said to flash and chose to do it while driving. Trial run
from deckhub first (`bimo-update.py --host 10.88.0.10 <binary>`): up in 0.6 s, `PONG ver=1.5.0`, log clean, the rail's
DISPATCH opened under a real finger. Then `--install --reboot`: the usual first-verify mismatch and one rewrite,
`FLASH ok blocks=252`, 36.5 s; after the reboot `PONG ver=1.5.0 size=1032192` (the slot is written in 4 KB blocks, so
the size it reports is the file rounded up) and a boot log with no resets.
- **The deck side exists now**, on the Pi only (the Pi's files are the source of truth; `clients/linux/deck_agent.py`
  here is an older copy and was not changed): `~/bimo/deck_agent.py` sends `tasks` when they change (at most every
  1.5 s, and every 10 s regardless), acts on `dispatch_new` / `dispatch_act`, and answers a `for=dispatch` take with
  `heard`. It talks to the deck's dispatcher, the user unit `deckdispatch` on port 8145. Both were installed from
  `AI-Cyberdeck/pi/deckdispatch/` (`deckdispatch_install.py`, `deploy_deck.sh`).
- Seen on the real display against the real deck: HOME MODEL, "2 TASKS", two DONE rows with their requests and
  results, the newest selected with its answer wrapped on the right.
- Still not tried on the hardware: SPEAK into the box, typing a request and SEND, APPROVE / DENY / CANCEL (the deck
  runs requests without asking, so ASK only appears if that is changed there), the mirror opening by itself.
- Seen in passing: a hub node that disconnects raises the "Node offline" toast over the request box for a few seconds.

## 9. Open items (first = what Benjamin asked for next)
1. **Full-screen map on the GPS/NAV tab**: today MAP mode is 960x640 beside the readout. A FULL button that hides the
   rail/top bar (like MIRROR's FULL, `ui_fullscreen`) and uses the whole 1600x720 would need the renderer to send
   1600x720 (or 1600x704, MCU-aligned) frames and `mirror_set_output(1600,720)` in `view_gps.c`'s `map_apply`.
2. Touch on the map (pan/zoom back to the renderer through the mirror TOUCH messages; `touch:false` in its hello today).
3. BIMO view: needs the BIMO Pi's agent (`clients/linux/bimo_agent.py`) deployed; SSH key access to that Pi
   (192.168.1.175 / Tailscale 100.81.177.23) was never set up from this PC.
4. H.264 through the V833's Cedar decoder would lift the mirror frame rate further; the MJPEG hardware path is in 8e.
5. The hub log view could use scroll; `empty_ip` on the MIRROR view's empty state sometimes shows blank after the
   tab row was added (cosmetic).

## 10. Where things live
- This repo (`V833-display`): `firmware/` (sources, `build.sh`, `lv_conf.h`, `overlay/` = the files written to the jffs2
  overlay, prebuilt `bimo` + `bimo.dbg`), `deploy/` (scripts + stock partition images), `clients/`, `docs/`, `tools/`
  (S100 charger probe etc.), `re/` + `parts/` + `photos/` (reverse engineering notes), `V833_board_notes.md`, `boot_log.txt`.
  Not in git: `build/` (toolchain + LVGL, 1.2 GB), `firmware/obj/`. Other projects that shared the folder (GIGA sketches,
  roadscout_esp32, ospree) are not part of this hand-off.
- On deckhub (`~/bimo/`): deck_agent.py, deck_map.py, bimo-mirror.py, bimo_uinput.py, bimohub.py, bimo_agent.py,
  radar_agent.py, obs_bridge.py (same files as `clients/linux/`), `tiles/` cache, `.map_external`, `.display_host`.
- Secrets: none in the repo. The house WiFi password is only in the display's `/etc/bimo.conf`; the deck token in
  `~/.config/deckd/api.token` on deckhub; the display's AP password is the default in `sysmon.c`.
