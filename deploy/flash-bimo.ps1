# flash-bimo.ps1 - write BIMO Face OS to the V833 rootfs partition over FEL.
# Only the rootfs partition (0x2E0000) is touched; boot0/U-Boot/kernel/DTB are untouched.
# Board must be in FEL mode (ground Puya flash pin 2, plug USB) with WinUSB bound (Zadig).
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$fel  = Join-Path $root "tools\sunxi-fel.exe"
$img  = Join-Path $PSScriptRoot "rootfs_bimo.sqsh"
$ROOTFS_OFF = "0x2E0000"
$ROOTFS_LEN = "0x260000"
$backup = Join-Path $PSScriptRoot "rootfs_before_flash.bin"

Write-Host "== BIMO flash ==" -ForegroundColor Cyan
& $fel version
if ($LASTEXITCODE -ne 0) { throw "FEL not reachable. Put the board in FEL (ground Puya pin2, plug USB) and bind WinUSB with Zadig." }

Write-Host "`n[1/3] Backing up current rootfs partition -> $backup"
& $fel spiflash-read $ROOTFS_OFF $ROOTFS_LEN $backup

Write-Host "`n[2/3] Writing $img to rootfs @ $ROOTFS_OFF"
& $fel spiflash-write $ROOTFS_OFF $img

Write-Host "`n[3/3] Verifying first 64 KB readback"
$chk = Join-Path $env:TEMP "bimo_verify.bin"
& $fel spiflash-read $ROOTFS_OFF "0x10000" $chk
$a = [IO.File]::ReadAllBytes($img)[0..65535]
$b = [IO.File]::ReadAllBytes($chk)
$ok = $true; for ($i=0; $i -lt 65536; $i++){ if ($a[$i] -ne $b[$i]) { $ok=$false; break } }
if ($ok) { Write-Host "VERIFY OK" -ForegroundColor Green } else { Write-Host "VERIFY MISMATCH - re-run or restore" -ForegroundColor Yellow }

Write-Host "`nDone. Power-cycle the board (out of FEL) to boot BIMO Face OS."
Write-Host "If it does not boot, run restore-stock.ps1 (board back in FEL) to put the original rootfs back."
