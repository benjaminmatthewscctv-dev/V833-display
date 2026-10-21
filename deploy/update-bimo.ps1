# update-bimo.ps1 - wireless firmware update (no USB): python tools\bimo-update.py with the same switches.
#   .\deploy\update-bimo.ps1                 run the new firmware\bimo on the display now (dev test)
#   .\deploy\update-bimo.ps1 -Install        and write it to NOR so it survives reboots
#   .\deploy\update-bimo.ps1 -Ping           reachable? which version?
# The display is found automatically (last address, USB tether, its own AP, beacon) or pass -Host.
# Key: first line of $HOME\.bimo-update.key (= update_key in the display's /etc/bimo.conf).
param([string]$Host = "", [switch]$Install, [switch]$Reboot, [switch]$Ping, [switch]$Restart, [string]$Binary = "")
$root = Split-Path $PSScriptRoot -Parent
$args = @()
if ($Host) { $args += @("--host", $Host) }
if ($Install) { $args += "--install" }
if ($Reboot) { $args += "--reboot" }
if ($Ping) { $args += "--ping" }
if ($Restart) { $args += "--restart" }
if ($Binary) { $args += $Binary }
$py = (Get-Command python -ErrorAction SilentlyContinue).Source
if (-not $py) { $py = (Get-Command py -ErrorAction SilentlyContinue).Source }
if (-not $py) { throw "python3 is needed (https://www.python.org/downloads/)" }
& $py (Join-Path $root "tools\bimo-update.py") @args
exit $LASTEXITCODE
