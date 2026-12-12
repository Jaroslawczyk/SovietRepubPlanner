# Start the game and enter the last save in ~50 s. Verified 2026-11-17.
#  - "Continue" needs media_soviet\saved_last; killing the game loses it, so keep a backup
#    (saved_last_bak) and restore it, else copy the newest folder from media_soviet\save.
#  - Main menu is ready ~25 s after start; the top menu item "Продолжить" at window (510,505)
#    exists only when saved_last exists. Loading takes ~25 s more.
#  - tools\click.ps1 must be DPI-aware (Windows scale 125%).
# -Exe SOVIET starts the DirectX 11.0 game, the default is the DirectX 11.1 one.
# -Restart kills a running game first. -NoLoad stops at the main menu.
# -Save "<folder in media_soviet\save>" starts from a fresh copy of that save every time (the save itself is not touched).
param([switch]$Restart, [switch]$NoLoad, [string]$Save = "23151 - My republic", [ValidateSet("SOVIET64", "SOVIET")][string]$Exe = "SOVIET64")
$root = "F:\steam\steamapps\common\SovietRepublic"
$ms = "$root\media_soviet"
$p = Get-Process SOVIET64, SOVIET -ErrorAction SilentlyContinue
if ($p -and -not $Restart) { "already running"; exit }
if ($p) { $p | Stop-Process -Force; $p | Wait-Process -Timeout 60 -ErrorAction SilentlyContinue; Start-Sleep 2 }   # a 7 GB game takes a while to exit: the dll stays locked till then
# the fresh build into the game folder (build.bat does not copy it: the running game locks the file)
$dll = "$root\DistrictPlanner\build\dinput8.dll"
if ((Test-Path $dll) -and (-not (Test-Path "$root\dinput8.dll") -or (Get-Item $dll).LastWriteTime -gt (Get-Item "$root\dinput8.dll").LastWriteTime)) {
    for ($k = 0; $k -lt 30; $k++) {   # the old game may still hold the file for a while after it was killed
        try { Copy-Item $dll "$root\dinput8.dll" -Force -ErrorAction Stop; "dinput8.dll updated from build"; break } catch { Start-Sleep 2 }
    }
}
if ($Save -and (Test-Path "$ms\save\$Save\header.bin")) {
  Remove-Item "$ms\saved_last" -Recurse -Force -EA 0
  Copy-Item "$ms\save\$Save" "$ms\saved_last" -Recurse; "saved_last from save\$Save"
} elseif (Test-Path "$ms\saved_last\header.bin") {
  Remove-Item "$ms\saved_last_bak" -Recurse -Force -EA 0
  Copy-Item "$ms\saved_last" "$ms\saved_last_bak" -Recurse
} elseif (Test-Path "$ms\saved_last_bak\header.bin") {
  Remove-Item "$ms\saved_last" -Recurse -Force -EA 0
  Copy-Item "$ms\saved_last_bak" "$ms\saved_last" -Recurse; "restored saved_last from backup"
} else {
  $n = Get-ChildItem "$ms\save" -Directory | Sort-Object LastWriteTime -Descending | Select-Object -First 1
  Remove-Item "$ms\saved_last" -Recurse -Force -EA 0
  Copy-Item $n.FullName "$ms\saved_last" -Recurse; "saved_last from $($n.Name)"
}
Start-Process -FilePath "$root\$Exe.exe" -WorkingDirectory $root
"started"
if ($NoLoad) { exit }
for ($i = 0; $i -lt 60 -and -not (Get-Process $Exe -EA 0 | Where-Object { $_.MainWindowHandle -ne 0 }); $i++) { Start-Sleep 1 }
Start-Sleep 25
& "$PSScriptRoot\click.ps1" -X 510 -Y 505
Start-Sleep 8
& "$PSScriptRoot\click.ps1" -X 510 -Y 505     # again, in case the menu was not ready yet (harmless on the loading screen)
Start-Sleep 25
& "$PSScriptRoot\shot.ps1" -Out "$env:TEMP\wrsr_loaded.png"
