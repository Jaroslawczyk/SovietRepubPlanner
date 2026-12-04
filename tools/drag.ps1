# Drag with the left button held from (x1,y1) to (x2,y2), game-window pixels in the 1920x1080 frame.
param([int]$X1, [int]$Y1, [int]$X2, [int]$Y2, [int]$Steps = 20)
. "$PSScriptRoot\gamewin.ps1" -Front
if (-not $GW) { "game not running"; exit 1 }
function S($x, $y) { [GW32]::SetCursorPos([int]($GW.X + $x * $GW.W / 1920), [int]($GW.Y + $y * $GW.H / 1080)) | Out-Null }
S $X1 $Y1; Start-Sleep -Milliseconds 300
[GW32]::mouse_event(1,1,0,0,0); Start-Sleep -Milliseconds 50; [GW32]::mouse_event(1,-1,0,0,0); Start-Sleep -Milliseconds 200
[GW32]::mouse_event(2,0,0,0,0); Start-Sleep -Milliseconds 150
for ($i = 1; $i -le $Steps; $i++) { S ($X1 + ($X2 - $X1) * $i / $Steps) ($Y1 + ($Y2 - $Y1) * $i / $Steps); Start-Sleep -Milliseconds 40 }
Start-Sleep -Milliseconds 150; [GW32]::mouse_event(4,0,0,0,0)
"dragged $X1,$Y1 -> $X2,$Y2"
