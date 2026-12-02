# Mouse wheel at game-window pixel (x,y) (1920x1080 frame): -Ticks > 0 rolls forward (zoom in), < 0 back.
param([int]$X, [int]$Y, [int]$Ticks = 1)
. "$PSScriptRoot\gamewin.ps1" -Front
if (-not $GW) { "game not running"; exit 1 }
$sx = [int]($GW.X + $X * $GW.W / 1920); $sy = [int]($GW.Y + $Y * $GW.H / 1080)
[GW32]::SetCursorPos($sx, $sy) | Out-Null; Start-Sleep -Milliseconds 100
$d = if ($Ticks -gt 0) { 120 } else { -120 }
for ($i = 0; $i -lt [Math]::Abs($Ticks); $i++) { [GW32]::mouse_event(0x800, 0, 0, $d, 0); Start-Sleep -Milliseconds 60 }
"wheel $Ticks at $X,$Y"
