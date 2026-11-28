# Industry test with a network report: waits for the save to load, lays out and builds the test zone for a product,
# then asks the mod for the network report (DistrictPlanner.report.txt) of the square round the zone.
# Run after tools\launch.ps1 -Restart. Prints the summary lines of the log.
param([string]$Product = "steel", [string]$Report = "-420 -3560 200", [int]$LoadWait = 90, [int]$BuildWait = 75)
$root = "F:\steam\steamapps\common\SovietRepublic"
Start-Sleep $LoadWait
Set-Content "$root\DistrictPlanner.indtest" $Product -NoNewline
Start-Sleep $BuildWait
Set-Content "$root\DistrictPlanner.netreport" $Report -NoNewline
Start-Sleep 5
Select-String -Path "$root\DistrictPlanner.log" -Pattern "industry summary|net report|road repair|industry zone: '.*(placed|no route)" |
  Select-Object -Last 14 | ForEach-Object { $_.Line }
