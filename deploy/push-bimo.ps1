# push-bimo.ps1 - developer loop: push firmware\bimo to the board over adb and
# (re)start it from /tmp. Nothing is written to flash. Use install-bimo.ps1 to
# make a build permanent.
#   .\push-bimo.ps1            # build is NOT run; run  bash firmware/build.sh  first
#   .\push-bimo.ps1 -Log       # also tail the app log
param([switch]$Log, [switch]$Shot)
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$adb  = "$env:LOCALAPPDATA\Android\Sdk\platform-tools\adb.exe"
$bin  = Join-Path $root "firmware\bimo"
if (-not (Test-Path $bin)) { throw "firmware\bimo not found - run: bash firmware/build.sh" }
& $adb get-state | Out-Null
Write-Host "== push $((Get-Item $bin).Length) bytes ==" -ForegroundColor Cyan
& $adb shell "killall bimo 2>/dev/null; sleep 2; true" | Out-Null
& $adb push $bin /tmp/bimo_new | Out-Null
& $adb shell 'mv /tmp/bimo_new /tmp/bimo; chmod 755 /tmp/bimo; (trap "" HUP; setsid /tmp/bimo </dev/null >/tmp/bimo.log 2>&1 &); sleep 4; ps | grep "/tmp/bimo" | grep -v grep'
& $adb forward tcp:5833 tcp:5833 | Out-Null
& $adb forward tcp:5834 tcp:5834 | Out-Null
Write-Host "adb forwards: localhost:5833 -> mirror, localhost:5834 -> hub" -ForegroundColor DarkGray
if ($Log) { & $adb shell "tail -n 40 /tmp/bimo.log" }
if ($Shot) {
    & $adb shell 'kill -USR1 $(pidof bimo); sleep 2' | Out-Null
    $raw = Join-Path $env:TEMP "bimo_ui.bgra"; $png = Join-Path $PSScriptRoot "ui_shot.png"
    & $adb pull /tmp/ui.bgra $raw | Out-Null
    & ffmpeg -v error -y -f rawvideo -pixel_format bgra -video_size 800x360 -i $raw $png
    Write-Host "screenshot: $png"
}
