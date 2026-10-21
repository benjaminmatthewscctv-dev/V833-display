# BIMO Mirror (Android)

Streams the phone screen to the BIMO display and lets the display tap, swipe
and press Back/Home/Recents/volume on the phone.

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
