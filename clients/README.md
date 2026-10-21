# BIMO display clients

Everything that talks to the display. The display runs two services and a
beacon:

| Port | Proto | Purpose |
|---|---|---|
| 5832/udp | beacon | `{"bimo":"display","name":..,"ip":..,"mirror":5833,"hub":5834}` every 2 s, broadcast on wifi and usb0 |
| 5833/tcp | mirror | screen mirror in: raw MJPEG **or** framed `BMR1` (adds identity + touch/key back-channel) |
| 5834/tcp | hub | JSON-lines control bus: telemetry, controls, log, events, radar alerts, view switching |
| 5835/tcp | audio | raw S16LE mono 16 kHz in -> the display's speaker and the car line-out (one client at a time, silence = idle) |
| 5836/tcp | update | firmware update, `tools/bimo-update.py` (needs `update_key` from `/etc/bimo.conf`) |

Addresses: `192.168.43.1` when the display is the access point (`BIMO-DECK`),
`192.168.7.1` over the USB-C NCM tether (Linux hosts), or whatever DHCP gave it
when it joined your network (shown on DECK and SYSTEM). All clients can also
auto-discover via the beacon.

## linux/ (Pi 5, cyberdeck, any Linux/Windows box)
| File | What |
|---|---|
| `bimohub.py` | hub client library + smoke test (`python3 bimohub.py --host 192.168.43.1 --view bimo`) |
| `bimo-mirror.py` | screen mirror client (mss or ffmpeg capture, touch injection via xdotool/ydotool) |
| `bimo_agent.py` | BIMO's Pi 5 agent: Pi health + robot controls (role `bimo`) |
| `deck_agent.py` | cyberdeck agent: host health, start/stop mirror, shortcuts (role `deck`) |
| `radar_agent.py` | radar detector bridge: serial/stdin line protocol or `--source sim` (role `radar`) |
| `obs_bridge.py` | OBS Studio (obs-websocket 5) → STUDIO panel: scenes, stream/record, mic (role `studio`) |

Point the display at your wifi without the on-screen keyboard (run from the project root; the display then
announces its new address on the beacon and falls back to its own AP if the network can't be joined for 60 s):
```bash
python clients/linux/bimohub.py --host 127.0.0.1 --wifi "My Network" "password"     # over adb forward
python clients/linux/bimohub.py --host 192.168.43.1 --ap "BIMO-DECK" "bimo-deck-2026" # back to its own AP
```

Zero-dependency mirror from anything with ffmpeg:
```bash
ffmpeg -f x11grab -framerate 15 -i :0 -vf scale=1280:-2 -pix_fmt yuvj420p -q:v 6 -f mjpeg tcp://192.168.43.1:5833
```
Run agents at boot with a systemd unit or `@reboot` cron line, e.g.
`@reboot sleep 20 && python3 /home/pi/bimo/bimo_agent.py` (auto-discovers the display).

## android/
Android Studio project: MediaProjection → JPEG → framed protocol, plus an
AccessibilityService so the display can tap/swipe/Back/Home the phone. See
`android/README.md`.

## Hub protocol cheat sheet
```
node -> display
 {"t":"hello","name":"BIMO","role":"bimo","ver":"1.0"}
 {"t":"telemetry","k":"batt","label":"Battery","v":87,"u":"%","min":0,"max":100}
 {"t":"telemetry","items":[{...},{...}]}
 {"t":"controls","items":[{"id":"rec","label":"RECORD","kind":"toggle","group":"Stream","color":"alert"},
                          {"id":"vol","label":"Mic","kind":"slider","min":0,"max":100,"v":60}]}
 {"t":"state","id":"rec","v":1}
 {"t":"log","lvl":"info|warn|err","msg":"..."}
 {"t":"event","title":"...","msg":"...","lvl":"info|warn|alert"}      -> toast + feed
 {"t":"radar","band":"Ka","freq":34.7,"str":7,"dir":"front","alert":true,"speed":64,"limit":55,"mode":"highway"}
 {"t":"radar","alert":false}
 {"t":"view","name":"radar"}        deck|mirror|cams|radar|bimo|cyberdeck|studio|system
 {"t":"tone","name":"notify"}       notify|ok|err|radar_k|radar_ka|laser
display -> node
 {"t":"hello","name":"BIMO-DISPLAY","ver":"1.0.0"}
 {"t":"ctrl","id":"rec","v":1}      (radar nodes also get {"t":"ctrl","id":"mute","v":1} and "mode" 0/1/2)
 {"t":"pong"}
```
Roles decide which panel a node lands on: `bimo` → BIMO, `deck` → DECK PC,
`studio` → STUDIO, `radar` → RADAR banner/view. Any other role still shows up
in the DECK node list and event feed.

## deck_agent.py + deck_map.py (cyberdeck, 2026-10-21)

`deck_agent.py` now publishes the deck's GPS receivers (`/gps` on the Pi's cyberdeck app, :8130) as hub `gps` messages, the Pi's
driving directions (`/nav`) as `nav`, drives the deck window's tabs (`/ui/tab`) from the display's CYBERDECK tab row and DECK PC buttons,
handles `nav_go` (text command from the display's GPS view) / `nav_stop`, and runs the map stream. Controls: MIRROR SCREEN, MIRROR ALL,
GPS/RADAR/DECK VIEW, STOP NAV, MAP STREAM, ZOOM +/-, ZOOM AUTO, HEADING UP, the ten deck tabs + NEXT PAGE, shortcuts.

`deck_map.py` (needs Pillow, present on deckhub) renders the map on the Pi - OSM tiles cached in ~/bimo/tiles, the route, destination
and deck marker, scale bar - and streams 960x640 JPEG frames to the display's mirror port with hello role `map`. Standalone:
`python3 deck_map.py --host <display> [--style osm|dark|light] [--heading-up]`. `bimo-mirror.py --output all` captures every output.
When deckhub's own renderer (`deck-display-map` unit, ~/cyberdeck/display_map.py, the real God's Eye View map) is connected it writes its pid
to `~/bimo/.map_external`; `deck_map.py` stands down while that pid is alive and resumes its OSM render if it goes away.

## Audio, sensors and the phone (1.1.0, 2026-10-21)

- **Audio in (5835)**: raw PCM, S16LE mono 16 kHz, no header. The display plays it on its speaker (I2S, card 1) and on the
  codec line-out (card 0, the car's AUX input on the harness); `audio_out=0|1|2` in `/etc/bimo.conf` = both / speaker /
  line-out. Alert tones are mixed in. Quick test: `ffmpeg -i x.wav -f s16le -ar 16000 -ac 1 - | nc <display> 5835`.
- **The cyberdeck's voice** (AI-Cyberdeck `pi/cyberdeck/display_audio.py`, unit `deck-display-audio`): a PipeWire null sink
  `bimo_display` on the Pi; whatever is played to it (`paplay -d bimo_display`, the deck's `play_out.sh`) is streamed to the
  display. The same service relays 5833 / 5834 / 5836 from the Pi to the display and accepts phone audio on the Pi's 5835
  (played into the sink, so it mixes with the voice) - the "via cyberdeck" mode of the phone app.
- **Phone app (`android/`, BIMO Link)**: screen mirror (5833), media audio through Android playback capture (5835) and live
  sensors + GPS as hub telemetry / a `gps` source (5834). Target = "Display direct" (the display's wifi, beacon discovery) or
  "Via cyberdeck" (the Pi's address). Apps that forbid playback capture stay silent; audio is 16 kHz mono (voice quality).
- **Wireless update (5836)**: `python tools/bimo-update.py [--install] [--host ..]` from the laptop, the Pi (`~/bimo/bimo-update.py`)
  or any PC with python3. Through the Pi's relay the display is updatable from anywhere that reaches the Pi
  (`--host <pi>`). Key file: `~/.bimo-update.key`.
