# One in-game scenario: fresh game, route built through DistrictPlanner.inftest, game sped up until construction ends, screenshots,
# counters from the log. usage: powershell -File tools\ingame_suite.ps1 -Name s3 -Test "100 1 1 x z x z ..." [-Set "infBridgeKind=3","infParallelDist=16"] [-Shots "x z zoom","x z zoom"]
param([string]$Name, [string]$Test, [string[]]$Set = @(), [string[]]$Shots = @(), [int]$Wait = 150, [switch]$Underground)
$root = "F:\steam\steamapps\common\SovietRepublic"; $dp = "$root\DistrictPlanner"; $out = "$dp\build\shots"
New-Item -ItemType Directory -Force $out | Out-Null
Get-Process SOVIET64 -EA 0 | Stop-Process -Force; Start-Sleep 4
$sf = "$root\DistrictPlanner.settings.txt"; $lines = if (Test-Path $sf) { Get-Content $sf } else { @() }
foreach ($kv in ($Set -split ",")) { $k, $v = $kv -split '=', 2; $lines = @($lines | Where-Object { $_ -notmatch "^$k " }) + "$k $v" }
Set-Content $sf $lines -Encoding ascii
& "$dp\tools\launch.ps1" -Restart | Out-Null; Start-Sleep 12
Set-Content "$root\DistrictPlanner.inftest" $Test -Encoding ascii
# the game may still be loading: the file is taken (deleted) by the mod only when a view exists
$tw = Get-Date; while ((Test-Path "$root\DistrictPlanner.inftest") -and ((Get-Date) - $tw).TotalSeconds -lt 360) { Start-Sleep 5 }
if (Test-Path "$root\DistrictPlanner.inftest") { "$Name : the mod did not take the test (game not loaded)"; exit 2 }
# wait until the log stops growing for 40 s (build and retries finished), at most $Wait*4 s
$log = "$root\DistrictPlanner.log"; $t0 = Get-Date; $size = 0; $still = 0
while (((Get-Date) - $t0).TotalSeconds -lt $Wait * 4) { Start-Sleep 10; $n = (Get-Item $log).Length; if ($n -eq $size) { $still += 10 } else { $still = 0; $size = $n }; if ($still -ge 40 -and ((Get-Date) - $t0).TotalSeconds -gt 90) { break } }
& "$dp\tools\click.ps1" -X 1144 -Y 24 | Out-Null; & "$dp\tools\click.ps1" -X 1144 -Y 24 | Out-Null; Start-Sleep 70   # construction runs at the fast speed
Set-Content "$root\DistrictPlanner.uitest" "off" -Encoding ascii; Start-Sleep 2
if ($Underground) { & "$dp\tools\key.ps1" -Vk 0x72 -Scan 0x3D }
$i = 0
foreach ($s in (($Shots -join ',') -split ',')) {   # (-File passes the list as one string)
    $x, $z, $zoom = $s -split ' '
    # zoom is counted from fully zoomed out (the camera keeps its height: zoomed in by itself it ends up in the ground)
    & "$dp\tools\wheel.ps1" -X 960 -Y 540 -Ticks -20 | Out-Null
    if ([int]$zoom) { & "$dp\tools\wheel.ps1" -X 960 -Y 540 -Ticks ([int]$zoom) | Out-Null }
    Start-Sleep 2; Set-Content "$root\DistrictPlanner.goto" "$x $z" -Encoding ascii; Start-Sleep 6
    & "$dp\tools\shot.ps1" -Out "$out\${Name}_$i.png" | Out-Null; $i++
}
"$Name : " + (python "$dp\tools\suite_report.py" $log) -join "`n"
