# Camera turn round the point under the cursor: Alt held (MOUSE_POINT_ROTATION), the mouse moved by (dx, dy) game-window pixels.
param([int]$X = 960, [int]$Y = 540, [int]$DX = 0, [int]$DY = -200, [int]$Steps = 20)
. "$PSScriptRoot\gamewin.ps1" -Front
if (-not $GW) { "game not running"; exit 1 }
Add-Type -Namespace K -Name U -MemberDefinition '[DllImport("user32.dll")] public static extern void keybd_event(byte b, byte s, uint f, int e);'
function S($x, $y) { [GW32]::SetCursorPos([int]($GW.X + $x * $GW.W / 1920), [int]($GW.Y + $y * $GW.H / 1080)) | Out-Null }
S $X $Y; Start-Sleep -Milliseconds 300
[K.U]::keybd_event(0x12, 0, 0, 0); Start-Sleep -Milliseconds 200
for ($i = 1; $i -le $Steps; $i++) { S ($X + $DX * $i / $Steps) ($Y + $DY * $i / $Steps); Start-Sleep -Milliseconds 40 }
Start-Sleep -Milliseconds 200; [K.U]::keybd_event(0x12, 0, 2, 0)
"alt-rotated $DX,$DY"
