# Park test: waits for the save to load, builds the test park in the view centre (DistrictPlanner.parktest),
# waits, then says whether the game is still running and prints the park lines of the log.
# Run after tools\launch.ps1 -Restart.
param([int]$LoadWait = 90, [int]$BuildWait = 60)
$root = "F:\steam\steamapps\common\SovietRepublic"
Start-Sleep $LoadWait
New-Item "$root\DistrictPlanner.parktest" -ItemType File -Force | Out-Null
Start-Sleep $BuildWait
if (Get-Process SOVIET64 -ErrorAction SilentlyContinue) { "GAME RUNNING" } else { "GAME CRASHED" }
Select-String -Path "$root\DistrictPlanner.log" -Pattern "^park|CRASH|crash at|exception" | Select-Object -Last 8 | ForEach-Object { $_.Line }
