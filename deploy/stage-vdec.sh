#!/usr/bin/env bash
# stage-vdec.sh - put the hardware decoder helper + its codec libraries on the display's SD card and run the self-test.
#   bash deploy/stage-vdec.sh [display host]        (default: the display's hotspot address)
# Uses the update port (tools/bimo-update.py --put / --vdec-test); the firmware then starts the helper itself at boot
# (firmware/vdec.c) once /mnt/sd/bimo/vdec/bimo-vdec exists. Rerun after `bash build/vdec/build.sh`.
set -euo pipefail
HOST="${1:-10.57.95.199}"
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$HERE/build/vdec/out"
UP=(python "$HERE/tools/bimo-update.py" --host "$HOST")
for f in libcdc_base.so libMemAdapter.so libvdecoder.so libVE.so libvideoengine.so libawmjpegplus.so libawh264.so bimo-vdec; do
  echo "== put $f"; "${UP[@]}" --put "$OUT/$f:/mnt/sd/bimo/vdec/$f"
done
echo "== put test frame"; "${UP[@]}" --put "$HERE/deploy/bimo_full.jpg:/mnt/sd/bimo/vdec/test.jpg"
echo "== self-test (20 decodes of a 720x1280 JPEG)"; "${UP[@]}" --vdec-test /mnt/sd/bimo/vdec/test.jpg --count 20
