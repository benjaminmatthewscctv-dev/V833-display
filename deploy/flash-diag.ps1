# flash-diag.ps1 - write the diagnostic overlay (adds /etc/init.d/S99zdiag) to the overlay partition.
# Only the overlay partition (0xF40000, disposable jffs2) is written. If it fails to mount, the
# firmware just reformats it and boots stock. Board must be in FEL mode (WinUSB bound).
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$fel  = Join-Path $root "tools\sunxi-fel.exe"
$img  = Join-Path $PSScriptRoot "overlay_diag.jffs2"
$OFF  = "0xF40000"
$LEN  = "0x80000"
$backup = Join-Path $PSScriptRoot "overlay_before_diag.bin"

Write-Host "== Flash diagnostic overlay ==" -ForegroundColor Cyan
if (-not (Test-Path $img)) { throw "Missing $img" }
& $fel version
if ($LASTEXITCODE -ne 0) { throw "FEL not reachable. Put the board in FEL (ground Puya pin2, plug USB-C) and bind WinUSB with Zadig." }

Write-Host "`n[1/3] Backing up current overlay -> $backup"
& $fel spiflash-read $OFF $LEN $backup

Write-Host "`n[2/3] Writing $img to overlay @ $OFF"
& $fel spiflash-write $OFF $img

Write-Host "`n[3/3] Verifying full 512 KB readback"
$chk = Join-Path $env:TEMP "overlay_verify.bin"
& $fel spiflash-read $OFF $LEN $chk
$a = [IO.File]::ReadAllBytes($img); $b = [IO.File]::ReadAllBytes($chk)
$ok = ($a.Length -eq $b.Length)
if ($ok) { for ($i=0; $i -lt $a.Length; $i++){ if ($a[$i] -ne $b[$i]) { $ok=$false; Write-Host ("mismatch at 0x{0:X}" -f $i); break } } }
if ($ok) { Write-Host "VERIFY OK" -ForegroundColor Green } else { Write-Host "VERIFY MISMATCH - re-run" -ForegroundColor Yellow }

Write-Host "`nDone. Power-cycle the board OUT of FEL (normal boot) and let it run ~40 s."
Write-Host "The hook gathers USB/OTG state and writes it to the bootlogo partition."
Write-Host "Then put the board back in FEL and run read-diag.ps1 to read the results."
