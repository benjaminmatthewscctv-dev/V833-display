#!/usr/bin/env bash
# build.sh - the hardware video decoder helper for the V833 display (bimo-vdec) and the Allwinner CedarC framework
# libraries it needs, cross-compiled for the display's musl libc with Zig (zig cc -target arm-linux-musleabihf).
#
#   sources     build/cedarc-sdk/libcedarc  (Tina V833 SDK: framework source + prebuilt codec cores, musl armhf)
#   output      build/vdec/out/{libcdc_base.so, libMemAdapter.so, libvdecoder.so, bimo-vdec}
#               plus the prebuilt libVE.so libvideoengine.so libawmjpegplus.so libawh264.so copied beside them
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
SDK="$ROOT/build/cedarc-sdk/mw/libcedarc"          # the V833 (sun8iw19p1) middleware tree: its libVE knows this chip
PRE="$SDK/library"
ZIG="$(find "$ROOT/build/tc/zig" -name zig.exe | head -1)"
OUT="$HERE/out"; mkdir -p "$OUT"
# zig is a Windows program: give it Windows-style paths (E:/...), not Git Bash ones (/e/...)
HERE="$(cygpath -m "$HERE")"; SDK="$(cygpath -m "$SDK")"; PRE="$(cygpath -m "$PRE")"; OUT="$(cygpath -m "$OUT")"
T="-target arm-linux-musleabihf -mcpu=cortex_a7"
CF="-O2 -fPIC -D_GNU_SOURCE -DCONF_USE_IOMMU -DCONF_ARMV7_A_NEON -DCONF_KERNEL_LINUX \
    -Wno-everything \
    -I$SDK/include -I$SDK/base/include -I$SDK/vdecoder -I$SDK/vdecoder/include -I$SDK/memory -I$HERE"
cc() { "$ZIG" cc $T $CF "$@"; }

echo "== libcdc_base"
cc -shared -Wl,-soname,libcdc_base.so -o "$OUT/libcdc_base.so" \
   "$SDK"/base/CdcSysinfo.c "$SDK"/base/CdcMessageQueue.c "$SDK"/base/CdcIonUtil.c \
   "$HERE/time64_shim.c" -lpthread -lrt
echo "== libMemAdapter"
cc -shared -Wl,-soname,libMemAdapter.so -o "$OUT/libMemAdapter.so" \
   "$SDK"/memory/memoryAdapter.c "$SDK"/memory/ionMemory/ionAlloc.c \
   "$OUT/libcdc_base.so" "$PRE/libVE.so"
echo "== libvdecoder"
cc -shared -Wl,-soname,libvdecoder.so -o "$OUT/libvdecoder.so" \
   "$SDK"/vdecoder/fbm.c "$SDK"/vdecoder/pixel_format.c "$SDK"/vdecoder/vdecoder.c \
   "$SDK"/vdecoder/sbm/sbmStream.c "$SDK"/vdecoder/sbm/sbmFrameH265.c "$SDK"/vdecoder/sbm/sbmFrameH264.c \
   "$SDK"/vdecoder/sbm/sbmFrameBase.c \
   "$OUT/libcdc_base.so" "$OUT/libMemAdapter.so" "$PRE/libVE.so" "$PRE/libvideoengine.so" -ldl -lpthread
python -I "$HERE/fixneeded.py" "$OUT/libMemAdapter.so" "$OUT/libvdecoder.so"
for f in libVE.so libvideoengine.so libawmjpegplus.so libawh264.so; do cp -f "$PRE/$f" "$OUT/"; done; rm -f "$OUT/libawmjpeg.so"
if [ -f "$HERE/bimo-vdec.c" ]; then
  echo "== bimo-vdec"
  cc -o "$OUT/bimo-vdec" "$HERE/bimo-vdec.c" "$OUT/libvdecoder.so" "$OUT/libMemAdapter.so" "$OUT/libcdc_base.so" "$PRE/libVE.so" "$PRE/libvideoengine.so" -lpthread -ldl -Wl,-rpath,/mnt/sd/bimo/vdec -Wl,-rpath,/tmp/vdec
  python -I "$HERE/fixneeded.py" "$OUT/bimo-vdec"
fi
ls -la "$OUT" | awk '{print $5, $9}' | grep -v "^$"
echo "BUILD OK -> $OUT"
