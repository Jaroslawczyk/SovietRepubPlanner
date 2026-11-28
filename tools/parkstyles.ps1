# Park styles test: generates every park style (no build) in the view centre, then builds the styles given in -Build
# side by side, and prints the park lines of the log. Run after tools\launch.ps1 -Restart (save loaded).
param([string[]]$Build = @(), [int]$BuildWait = 70)
$root = "F:\steam\steamapps\common\SovietRepublic"
$flag = "$root\DistrictPlanner.parktest"
function Send-Flag($text) { Set-Content -Path $flag -Value $text -Encoding ascii; $t = 0; while ((Test-Path $flag) -and $t -lt 60) { Start-Sleep 1; $t++ } }
for ($s = 1; $s -le 9; $s++) { Send-Flag "P-$s-0-50-50-1 0 0 0"; Start-Sleep 1 }
$dx = 0
foreach ($b in $Build) { Send-Flag "$b $dx 0 1"; Start-Sleep $BuildWait; $dx += 200 }
if (Get-Process SOVIET64 -ErrorAction SilentlyContinue) { "GAME RUNNING" } else { "GAME CRASHED" }
Select-String -Path "$root\DistrictPlanner.log" -Pattern "^park|CRASH|crash at|exception" | Select-Object -Last (12 + 3 * $Build.Count) | ForEach-Object { $_.Line }
