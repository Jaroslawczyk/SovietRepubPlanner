param([string]$Out = "$env:TEMP\wrsr_shot.png")
# The game window's client area wherever it is (tools\gamewin.ps1); falls back to the old 1920x1080 at 320,180.
. "$PSScriptRoot\gamewin.ps1"
Add-Type -AssemblyName System.Drawing
$x = 320; $y = 180; $w = 1920; $h = 1080
if ($GW -and $GW.W -gt 0) { $x = $GW.X; $y = $GW.Y; $w = $GW.W; $h = $GW.H }
$b = New-Object System.Drawing.Bitmap $w,$h
$g = [System.Drawing.Graphics]::FromImage($b)
$g.CopyFromScreen($x,$y,0,0,$b.Size)
$b.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
$g.Dispose(); $b.Dispose()
Write-Output $Out
