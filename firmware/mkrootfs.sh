#!/usr/bin/env bash
# Repack the BIMO rootfs squashfs from the built binary.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
cd "$HERE"
[ -f bimo ] || { echo "build bimo first: bash build.sh"; exit 1; }
rm -rf root && mkdir -p root/dev root/proc root/sys
cp bimo root/pseudo_init        # kernel cmdline runs init=/pseudo_init
cp bimo root/init               # fallback init name
chmod +x root/pseudo_init root/init
mksquashfs root rootfs_bimo.sqsh -comp gzip -noappend -all-root -no-xattrs
cp -f rootfs_bimo.sqsh "$HERE/../deploy/rootfs_bimo.sqsh"
SZ=$(stat -c%s rootfs_bimo.sqsh); PART=$((0x260000))
echo "rootfs_bimo.sqsh = $SZ bytes (partition 0x260000 = $PART) : $([ $SZ -le $PART ] && echo FITS || echo TOO BIG)"
echo "copied to deploy/rootfs_bimo.sqsh"
