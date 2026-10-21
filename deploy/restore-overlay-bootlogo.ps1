# restore-overlay-bootlogo.ps1 - put the stock overlay + bootlogo back (undo flash-diag.ps1).
# Board must be in FEL mode (WinUSB bound).
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$fel  = Join-Path $root "tools\sunxi-fel.exe"

Write-Host "== Restore stock overlay + bootlogo ==" -ForegroundColor Cyan
& $fel version
if ($LASTEXITCODE -ne 0) { throw "FEL not reachable. Put the board in FEL and bind WinUSB with Zadig." }

Write-Host "`nRestoring overlay (0xF40000)"
& $fel spiflash-write 0xF40000 (Join-Path $PSScriptRoot "overlay_stock.bin")
Write-Host "Restoring bootlogo (0xFC0000)"
& $fel spiflash-write 0xFC0000 (Join-Path $PSScriptRoot "bootlogo_stock.bin")

Write-Host "`nDone. Power-cycle normally. (This does not touch the USB OTG patch.)"
Write-Host "To also revert USB back to host mode, run restore-uboot.ps1."
