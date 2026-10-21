# restore-uboot.ps1 - put the original (stock) U-Boot/DTB region back (undo flash-otg-device.ps1).
# Board must be in FEL mode with WinUSB bound.
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$fel  = Join-Path $root "tools\sunxi-fel.exe"
$img  = Join-Path $PSScriptRoot "uboot_pkg_stock.bin"
$OFF  = "0x10000"
$LEN  = "0x40000"

Write-Host "== Restore stock U-Boot/DTB region ==" -ForegroundColor Cyan
if (-not (Test-Path $img)) { throw "Missing $img" }
& $fel version
if ($LASTEXITCODE -ne 0) { throw "FEL not reachable. Put the board in FEL and bind WinUSB with Zadig." }

Write-Host "`nWriting stock region ($img) to $OFF"
& $fel spiflash-write $OFF $img

Write-Host "`nVerifying full 256 KB readback"
$chk = Join-Path $env:TEMP "otg_restore_verify.bin"
& $fel spiflash-read $OFF $LEN $chk
$a = [IO.File]::ReadAllBytes($img)
$b = [IO.File]::ReadAllBytes($chk)
$ok = ($a.Length -eq $b.Length)
if ($ok) { for ($i=0; $i -lt $a.Length; $i++){ if ($a[$i] -ne $b[$i]) { $ok=$false; break } } }
if ($ok) { Write-Host "RESTORE VERIFY OK" -ForegroundColor Green } else { Write-Host "VERIFY MISMATCH - re-run" -ForegroundColor Yellow }

Write-Host "`nDone. Power-cycle the board (out of FEL) to boot stock host-mode USB."
