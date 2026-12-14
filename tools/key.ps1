# One key press as a hardware scan code: tools\key.ps1 -Vk 0x72 -Scan 0x3D  (F3 = game's underground view). Game window must be in front.
param([int]$Vk, [int]$Scan)
. "$PSScriptRoot\gamewin.ps1" -Front
Add-Type -Namespace K2 -Name U -MemberDefinition '[DllImport("user32.dll")] public static extern void keybd_event(byte b, byte s, uint f, UIntPtr e);'
[K2.U]::keybd_event([byte]$Vk, [byte]$Scan, 8, [UIntPtr]::Zero); Start-Sleep -Milliseconds 80; [K2.U]::keybd_event([byte]$Vk, [byte]$Scan, 10, [UIntPtr]::Zero)
