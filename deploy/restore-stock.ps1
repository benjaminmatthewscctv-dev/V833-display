# restore-stock.ps1 - put the original stock rootfs back (undo a BIMO flash).
# Board must be in FEL mode. Restores only the rootfs partition from the
# pristine slice taken from flash_dump_original.bin.
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$fel  = Join-Path $root "tools\sunxi-fel.exe"
$img  = Join-Path $PSScriptRoot "rootfs_stock.bin"
$ROOTFS_OFF = "0x2E0000"

Write-Host "== Restore stock rootfs ==" -ForegroundColor Cyan
& $fel version
if ($LASTEXITCODE -ne 0) { throw "FEL not reachable. Put the board in FEL and bind WinUSB." }

Write-Host "Writing stock rootfs back to $ROOTFS_OFF ..."
& $fel spiflash-write $ROOTFS_OFF $img
Write-Host "Done. Power-cycle to boot the original firmware." -ForegroundColor Green

# Full nuke option (uncomment to rewrite the entire 16MB flash from the original dump):
# & $fel spiflash-write 0x0 (Join-Path $root "flash_dump_original.bin")
