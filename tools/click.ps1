# Click at game-window pixel (x,y) given for a 1920x1080 client area; scaled to the real client size and placed at the
# window's real screen position (tools\gamewin.ps1). Brings the game to the front first. -NoClick only moves.
param([int]$X, [int]$Y, [switch]$NoClick)
. "$PSScriptRoot\gamewin.ps1" -Front
if (-not $GW) { "game not running"; exit 1 }
if ([GW32]::GetForegroundWindow() -ne $GW.Hwnd) { "game not in foreground"; exit 1 }
$sx = [int]($GW.X + $X * $GW.W / 1920); $sy = [int]($GW.Y + $Y * $GW.H / 1080)
[GW32]::SetCursorPos($sx, $sy) | Out-Null
Start-Sleep -Milliseconds 100
[GW32]::mouse_event(1,1,0,0,0); Start-Sleep -Milliseconds 50; [GW32]::mouse_event(1,-1,0,0,0)
Start-Sleep -Milliseconds 200
if (-not $NoClick) { [GW32]::mouse_event(2,0,0,0,0); Start-Sleep -Milliseconds 80; [GW32]::mouse_event(4,0,0,0,0); "clicked $X,$Y (screen $sx,$sy)" } else { "moved $X,$Y" }
