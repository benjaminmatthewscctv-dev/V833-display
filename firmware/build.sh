#!/usr/bin/env bash
# Cross-compile the BIMO Command OS app for the V833 (ARMv7 Cortex-A7, hardfp/neon).
# Static glibc binary: drops straight onto the musl-based stock rootfs.
set -e
unset MSYS_NO_PATHCONV   # gcc.exe needs MSYS path conversion for -I/c/... args
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
LVGL="$ROOT/build/lvgl"
CC="$(find "$ROOT/build/tc" -name 'arm-none-linux-gnueabihf-gcc.exe' | head -1)"
if [ -z "$CC" ]; then echo "toolchain gcc not found under build/tc"; exit 1; fi
STRIP="$(dirname "$CC")/arm-none-linux-gnueabihf-strip.exe"
echo "CC = $CC"
OBJ="$HERE/obj"; mkdir -p "$OBJ"

LVCFLAGS="-I$HERE -I$ROOT/build -O2 -g -funwind-tables -ffunction-sections -fdata-sections -Wall -Wno-unused-function -Wno-misleading-indentation \
 -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard -DLV_CONF_INCLUDE_SIMPLE"
CFLAGS="-I$HERE -I$ROOT/build -O2 -ftree-vectorize -g -funwind-tables -ffunction-sections -fdata-sections -Wall -Wno-unused-function -Wno-misleading-indentation \
 -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard -DLV_CONF_INCLUDE_SIMPLE"
LDFLAGS="-static -Wl,--gc-sections -lm -lpthread"

# LVGL is compiled once into a static archive (rebuild with: rm firmware/obj/liblvgl.a)
if [ ! -f "$OBJ/liblvgl.a" ] || [ "$HERE/lv_conf.h" -nt "$OBJ/liblvgl.a" ]; then
  echo "compiling LVGL..."
  mapfile -t LVSRC < <(find "$LVGL/src" -name '*.c')
  rm -f "$OBJ"/lv_*.o
  n=0
  for s in "${LVSRC[@]}"; do
    o="$OBJ/lv_$(echo "${s#$LVGL/src/}" | tr '/' '_' | sed 's/\.c$/.o/')"
    "$CC" $LVCFLAGS -w -c "$s" -o "$o" &
    n=$((n+1)); if [ $((n % 8)) -eq 0 ]; then wait; fi
  done
  wait
  "$(dirname "$CC")/arm-none-linux-gnueabihf-ar.exe" rcs "$OBJ/liblvgl.a" "$OBJ"/lv_*.o
  echo "LVGL archive: $(ls -la "$OBJ/liblvgl.a" | awk '{print $5}') bytes"
fi

APP="main.c ui.c view_deck.c view_mirror.c view_cams.c view_radar.c view_gps.c view_hub.c view_system.c view_dispatch.c \
 net.c mirror.c hub.c json.c sysmon.c camera.c audio.c update.c voice.c vdec.c sdcard.c nl80211ps.c tjpgd.c"
echo "compiling app..."
cd "$HERE"
"$CC" $CFLAGS $APP "$OBJ/liblvgl.a" $LDFLAGS -o "$HERE/bimo"
cp -f "$HERE/bimo" "$HERE/bimo.dbg"; "$STRIP" "$HERE/bimo" || true
ls -la "$HERE/bimo"
# the display keeps the binary in the last 256 blocks of the extend partition: 1 MB exactly (update.c MAX_BIN, deploy/install-bimo.ps1)
SIZE=$(wc -c < "$HERE/bimo"); LIMIT=$((256 * 4096))
if [ "$SIZE" -gt "$LIMIT" ]; then echo "TOO BIG: $SIZE bytes, the flash slot holds $LIMIT (over by $((SIZE - LIMIT))). It will be refused by the updater."; exit 1; fi
echo "BUILD OK -> firmware/bimo ($SIZE bytes, $((LIMIT - SIZE)) to spare in the 1 MB flash slot)"
