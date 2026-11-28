# Places buildings one by one through the mod (DistrictPlanner.placetest "type x z ang mirror") and prints the
# network report (connection records read from the game) after each. Run after tools\launch.ps1 -Restart.
param([string[]]$Jobs = @("coal_processing -420 -3600 0 0", "coal_processing -300 -3600 0 1"), [int]$LoadWait = 90)
$root = "F:\steam\steamapps\common\SovietRepublic"
Start-Sleep $LoadWait
foreach ($j in $Jobs) {
  Set-Content "$root\DistrictPlanner.placetest" $j -NoNewline
  $t = 0; while ((Test-Path "$root\DistrictPlanner.placetest") -and $t -lt 60) { Start-Sleep 1; $t++ }
  Start-Sleep 4
  "=== $j"
  Get-Content "$root\DistrictPlanner.report.txt" | Where-Object { $_ -match "^B |conn kind|SUMMARY" }
}
Select-String -Path "$root\DistrictPlanner.log" -Pattern "instant build: '" | Select-Object -Last 4 | ForEach-Object { $_.Line }
