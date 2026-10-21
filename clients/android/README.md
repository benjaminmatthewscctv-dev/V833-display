# BIMO Link (Android)

The phone's link to the BIMO display, Android-Auto style without the rest: screen mirror (the display can
tap, swipe and press Back/Home/Recents/volume on the phone), the phone's media audio on the display's speaker
and the car stereo, and live sensors + GPS on the display's hub. Each part is a checkbox; the target is the
display itself ("direct") or the cyberdeck Pi ("via cyberdeck": the Pi relays everything and mixes the audio
with its own voice prompts).

## Build
Open `clients/android` in Android Studio (Hedgehog or newer), let it sync, then
**Run** on the phone (or *Build > Build APK*). No special SDK components beyond
API 34 are needed.

## Use
1. Connect the phone to the display's wifi (`BIMO-DECK`, password from the
   display's SYSTEM > NETWORK page) or put both on the same network.
2. Open BIMO Mirror. Leave the address blank to auto-discover the display
   (UDP beacon on 5832) or type it (`192.168.43.1` in AP mode).
3. Pick the stream width (720 px is a good balance on the single-core V833),
   quality and max fps, tap **START MIRROR** and accept the capture prompt.
4. For touch control from the display, tap **ENABLE TOUCH FROM DISPLAY** and
   turn on *BIMO Mirror* under Accessibility once.

## How it works
- `MirrorService` — foreground service: MediaProjection → VirtualDisplay →
  ImageReader (RGBA) → JPEG → framed `BMR1` protocol over TCP 5833. Rate-limited
  to the chosen fps; only the newest frame is sent (no backlog).
- `TouchService` — AccessibilityService that turns the display's normalized
  touch events into `dispatchGesture` taps/swipes and global key actions.
- `Proto` — the 12-byte framing shared with the display and the Linux client.
- `AudioStreamer` — MediaProjection playback capture (media / game / navigation usages) → S16LE mono 16 kHz →
  TCP 5835 (silence is not sent). Needs RECORD_AUDIO; apps that opt out of capture are silent.
- `SensorHub` — hub client (TCP 5834, role `phone`): accel / gyro / compass / pressure / light / battery as
  telemetry, the phone's GPS as a `gps` source (`src: phone`) once a second. Needs the location permission.
- Target mode: "Display direct" uses the display address (blank = beacon discovery); "Via cyberdeck" uses the
  Pi's address (hotspot) - the Pi's `display_audio.py` listens on the same three ports and forwards them.
