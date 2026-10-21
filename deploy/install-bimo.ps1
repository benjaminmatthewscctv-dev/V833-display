# install-bimo.ps1 - make the current firmware\bimo build permanent on the board.
#
# How boot works (stock chain untouched): S12app sources /etc/tc_hook (on the
# writable overlay) instead of starting sdvcam. tc_hook dd's the bimo binary
# out of the tail of the 'extend' partition (/dev/mtdblock4 @ 8 MB, past the
# /usr squashfs) into /tmp and launches it. This script, over adb:
#   1. writes firmware\bimo to the extend tail (block 2048, 4 KB blocks)
#   2. verifies it by md5
#   3. writes /etc/tc_hook with the matching block count
#   4. installs /etc/init.d/S99zdiag (adb gadget bring-up, no UDC-rebind loop)
# Undo: deploy\restore-stock.ps1 (FEL) puts the stock rootfs back; deleting
# /etc/tc_hook on the overlay re-enables sdvcam.
param([switch]$NoReboot)
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$adb  = "$env:LOCALAPPDATA\Android\Sdk\platform-tools\adb.exe"
$bin  = Join-Path $root "firmware\bimo"
$hook = Join-Path $root "firmware\overlay\upperdir\etc\tc_hook"
$diag = Join-Path $root "firmware\overlay\upperdir\etc\init.d\S99zdiag"
if (-not (Test-Path $bin)) { throw "firmware\bimo not found - run: bash firmware/build.sh" }
$size = (Get-Item $bin).Length
$blocks = [math]::Ceiling($size / 4096)
if ($size -gt 7MB) { throw "binary is $size bytes; the extend tail budget is ~8 MB" }
# verify against the zero-padded image (dd conv=sync pads the last 4 KB block; busybox has no head -c)
$padded = New-Object byte[] ($blocks * 4096)
[Array]::Copy([IO.File]::ReadAllBytes($bin), $padded, $size)
$md5 = ([System.Security.Cryptography.MD5]::Create().ComputeHash($padded) | ForEach-Object { $_.ToString("x2") }) -join ""
Write-Host "== install bimo: $size bytes = $blocks blocks, padded md5 $md5 ==" -ForegroundColor Cyan

& $adb get-state | Out-Null
& $adb push $bin /tmp/bimo_install | Out-Null
Write-Host "[1/4] writing extend tail (mtdblock4 @ block 2048)"
& $adb shell "dd if=/tmp/bimo_install of=/dev/mtdblock4 bs=4096 seek=2048 conv=sync 2>&1 | tail -1; sync; sleep 2"
# verify from the raw MTD char device (bypasses the mtdblock page cache, which once
# returned the written data while the NOR itself held something else)
Write-Host "[2/4] verifying from /dev/mtd4"
& $adb shell "sync; echo 3 > /proc/sys/vm/drop_caches" | Out-Null
$chk = (& $adb shell "dd if=/dev/mtd4 bs=4096 skip=2048 count=$blocks 2>/dev/null | md5sum").Split(" ")[0]
if ($chk -ne $md5) {
    Write-Host "      mismatch ($chk) - rewriting once more" -ForegroundColor Yellow
    & $adb shell "dd if=/tmp/bimo_install of=/dev/mtdblock4 bs=4096 seek=2048 conv=sync 2>/dev/null; sync; sleep 2; echo 3 > /proc/sys/vm/drop_caches" | Out-Null
    $chk = (& $adb shell "dd if=/dev/mtd4 bs=4096 skip=2048 count=$blocks 2>/dev/null | md5sum").Split(" ")[0]
    if ($chk -ne $md5) { throw "VERIFY FAILED: flash md5 $chk != $md5 (tc_hook untouched; the previous image is still what boots)" }
}
Write-Host "      ok" -ForegroundColor Green

Write-Host "[3/4] writing /etc/tc_hook (count=$blocks)"
$hookText = (Get-Content $hook -Raw) -replace "count=\d+", "count=$blocks"
$tmp = Join-Path $env:TEMP "tc_hook"; [IO.File]::WriteAllText($tmp, $hookText.Replace("`r`n", "`n"))
& $adb push $tmp /etc/tc_hook | Out-Null
& $adb shell "chmod 755 /etc/tc_hook"
Write-Host "[4/4] installing /etc/init.d/S99zdiag"
$tmp2 = Join-Path $env:TEMP "S99zdiag"; [IO.File]::WriteAllText($tmp2, (Get-Content $diag -Raw).Replace("`r`n", "`n"))
& $adb push $tmp2 /etc/init.d/S99zdiag | Out-Null
& $adb shell "chmod 755 /etc/init.d/S99zdiag; sync"
Write-Host "installed. tc_hook:" -ForegroundColor Green
& $adb shell "grep -E 'dd if' /etc/tc_hook"
if (-not $NoReboot) {
    Write-Host "rebooting board (wifi down first, forced reboot)..." -ForegroundColor Yellow
    & $adb shell "killall bimo hostapd udhcpd wpa_supplicant udhcpc 2>/dev/null; ifconfig wlan0 down 2>/dev/null; rmmod bcmdhd 2>/dev/null; sync; sleep 1; reboot -f" | Out-Null
}
