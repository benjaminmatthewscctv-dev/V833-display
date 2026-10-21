# Deploy guide — BIMO Command OS

Stock boot chain stays (boot0 → U-Boot → Linux 4.9.118). `/etc/tc_hook` on the
writable overlay makes `S12app` launch our binary from the tail of the `extend`
partition instead of the stock `sdvcam`. Everything below works over the USB-C
adb link (device serial `bimo0001`).

| Script | Use |
|---|---|
| `push-bimo.ps1 [-Log] [-Shot]` | dev loop: push `firmware\bimo`, restart it from `/tmp`, set adb port forwards (5833/5834); `-Shot` grabs a screenshot to `deploy\ui_shot.png` |
| `install-bimo.ps1 [-NoReboot]` | permanent: writes the binary to the extend tail (md5-verified), rewrites `/etc/tc_hook` with the block count, installs `/etc/init.d/S99zdiag` (adb + NCM composite gadget), forced reboot |
| `flash-bimo.ps1` / `restore-stock.ps1` | FEL-mode rootfs flash/restore from the original Face OS work (not needed for the current overlay-based boot) |
| `restore-overlay-bootlogo.ps1`, `read-diag.ps1`, `flash-diag.ps1` | FEL helpers for the overlay/bootlogo partitions (recovery) |

Build first: `bash firmware/build.sh` (from Git Bash; the script unsets
`MSYS_NO_PATHCONV` itself).

## If the board does not come back
- Plain `reboot` from a shell can hang the board while the wifi driver is torn
  down; the firmware's own REBOOT button and `install-bimo.ps1` bring wifi down
  and use `reboot -f`. A hung board needs a power cycle (long-press power or
  unplug). Once bimo's UI is up it arms the hardware watchdog (30 s), so a hang
  inside bimo self-resets.
- adb missing after boot: `adb kill-server; adb devices`. The gadget is bound by
  `S99zdiag` ~12 s after boot.
- To fall back to stock sdvcam: delete `/etc/tc_hook` on the overlay (via adb, or
  rewrite the overlay partition over FEL with `overlay_stock.bin`).
