# install-agent.ps1 - put one of the hub agents on a Linux box (BIMO's Pi, the
# cyberdeck, ...) and make it start at boot. Copies clients\linux\*.py to
# ~/bimo on the target, adds an @reboot cron line, and starts the agent now.
# The agent auto-discovers the display by its beacon on the same LAN.
#
#   .\install-agent.ps1 -Target pi@192.168.1.175 -Agent bimo_agent.py
#   .\install-agent.ps1 -Target techup-dev0@192.168.1.238 -Agent deck_agent.py
#   .\install-agent.ps1 -Target pi@bimo.local -Agent radar_agent.py -Args "--source serial --port /dev/ttyUSB0"
#
# You will be asked for the SSH password unless key auth is set up. To set up
# keys once (then everything is passwordless):
#   type $env:USERPROFILE\.ssh\id_ed25519.pub | ssh pi@192.168.1.175 "mkdir -p ~/.ssh; cat >> ~/.ssh/authorized_keys"
param(
    [Parameter(Mandatory = $true)][string]$Target,
    [Parameter(Mandatory = $true)][string]$Agent,
    [string]$Args = ""
)
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$src = Join-Path $root "clients\linux"
if (-not (Test-Path (Join-Path $src $Agent))) { throw "no such agent: $Agent (see clients\linux)" }
$base = [IO.Path]::GetFileNameWithoutExtension($Agent)

Write-Host "== copying clients to $Target`:~/bimo ==" -ForegroundColor Cyan
ssh $Target "mkdir -p ~/bimo"
scp -q (Join-Path $src "*.py") "$Target`:~/bimo/"

$remote = @"
cd ~/bimo
for p in `$(pgrep -f '^python3 $Agent'); do kill `$p 2>/dev/null; done
sleep 1
( crontab -l 2>/dev/null | grep -v '$Agent'; echo "@reboot sleep 25 && cd `$HOME/bimo && python3 $Agent $Args >> $base.log 2>&1" ) | crontab -
setsid nohup python3 $Agent $Args > $base.log 2>&1 < /dev/null & disown
sleep 8
echo '--- running:'; pgrep -af '^python3 $Agent' || echo '(not running - see ~/bimo/$base.log)'
echo '--- log:'; tail -n 6 $base.log
"@
ssh $Target $remote.Replace("`r`n", "`n")
Write-Host "done. The node should now appear on the display (DECK node list / its panel)." -ForegroundColor Green
