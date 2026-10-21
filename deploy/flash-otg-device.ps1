# flash-otg-device.ps1 - flip the V833 USB-C from host to device mode so ADB enumerates.
# Patches ONE DTB cell (usb_port_type 1->0 at flash 0x23863) by rewriting the U-Boot/DTB
# package region 0x10000..0x50000. boot0 and all partitions below 0x10000 / at/above
# 0x50000 (kernel, rootfs, etc.) are untouched. Non-secure boot: no signature to break.
# Board must be in FEL mode (ground Puya flash pin 2, plug USB-C) with WinUSB bound (Zadig).
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$fel  = Join-Path $root "tools\sunxi-fel.exe"
$img  = Join-Path $PSScriptRoot "uboot_pkg_patched.bin"
$OFF  = "0x10000"
$LEN  = "0x40000"
$backup = Join-Path $PSScriptRoot "uboot_pkg_before_flash.bin"

Write-Host "== V833 OTG->device (enable ADB) ==" -ForegroundColor Cyan
if (-not (Test-Path $img)) { throw "Missing $img" }
& $fel version
if ($LASTEXITCODE -ne 0) { throw "FEL not reachable. Put the board in FEL (ground Puya pin2, plug USB-C) and bind WinUSB with Zadig." }

Write-Host "`n[1/3] Backing up current U-Boot/DTB region -> $backup"
& $fel spiflash-read $OFF $LEN $backup

Write-Host "`n[2/3] Writing patched region ($img) to $OFF"
& $fel spiflash-write $OFF $img

Write-Host "`n[3/3] Verifying full 256 KB readback"
$chk = Join-Path $env:TEMP "otg_verify.bin"
& $fel spiflash-read $OFF $LEN $chk
$a = [IO.File]::ReadAllBytes($img)
$b = [IO.File]::ReadAllBytes($chk)
$ok = ($a.Length -eq $b.Length)
if ($ok) { for ($i=0; $i -lt $a.Length; $i++){ if ($a[$i] -ne $b[$i]) { $ok=$false; Write-Host ("mismatch at region-offset 0x{0:X}" -f $i); break } } }
if ($ok) { Write-Host "VERIFY OK" -ForegroundColor Green } else { Write-Host "VERIFY MISMATCH - re-run, or run restore-uboot.ps1" -ForegroundColor Yellow }

Write-Host "`nDone. Power-cycle the board OUT of FEL (normal boot) and connect USB-C to the PC."
Write-Host "It should now enumerate as an ADB device (VID 18D1 PID D002). If not, run restore-uboot.ps1."
