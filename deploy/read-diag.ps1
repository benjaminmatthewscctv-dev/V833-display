# read-diag.ps1 - read the diagnostic text the hook wrote to the bootlogo partition (mtdblock6).
# Board must be in FEL mode (WinUSB bound).
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$fel  = Join-Path $root "tools\sunxi-fel.exe"
$OFF  = "0xFC0000"
$LEN  = "0x20000"
$out  = Join-Path $PSScriptRoot "diag_readback.bin"

Write-Host "== Read diagnostic (bootlogo partition) ==" -ForegroundColor Cyan
& $fel version
if ($LASTEXITCODE -ne 0) { throw "FEL not reachable. Put the board in FEL and bind WinUSB with Zadig." }

& $fel spiflash-read $OFF $LEN $out
$bytes = [IO.File]::ReadAllBytes($out)

# JPEG magic (FF D8 FF) = still the stock splash => hook did NOT write (mount failed, or mtdblock6 read-only)
if ($bytes[0] -eq 0xFF -and $bytes[1] -eq 0xD8) {
  Write-Host "`nbootlogo still begins with a JPEG (FF D8) - the hook did NOT write here." -ForegroundColor Yellow
  Write-Host "Means: overlay didn't mount, OR the hook never ran, OR mtdblock6 is read-only."
} else {
  # print ASCII up to first long run of NULs
  $sb = New-Object System.Text.StringBuilder
  for ($i=0; $i -lt $bytes.Length; $i++) {
    $c = $bytes[$i]
    if ($c -eq 0) {
      # stop at a run of 16 nulls (end of text)
      $run=0; for ($j=$i; $j -lt [Math]::Min($i+16,$bytes.Length); $j++){ if ($bytes[$j] -eq 0){$run++} }
      if ($run -ge 16) { break } else { [void]$sb.Append(' ') }
    } elseif ($c -ge 9 -and $c -lt 127) { [void]$sb.Append([char]$c) }
  }
  Write-Host "`n--------------- DIAG ---------------" -ForegroundColor Green
  Write-Host $sb.ToString()
  Write-Host "------------------------------------" -ForegroundColor Green
}
Write-Host "`n(raw readback saved to $out)"
