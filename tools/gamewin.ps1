# Shared by click.ps1 / shot.ps1: the game window's client area on screen (any monitor layout, any window position;
# user 2026-11-29: the fixed 320,180 offset missed "Continue" on a 5120x1440 screen and the test never started).
# Sets $GW = @{ X; Y; W; H; Hwnd } in physical pixels. Brings the game to the front when -Front.
param([switch]$Front)
if (-not ("GW32" -as [type])) {
Add-Type @'
using System; using System.Runtime.InteropServices; using System.Text;
public class GW32 {
 [StructLayout(LayoutKind.Sequential)] public struct R { public int l,t,r,b; }
 [StructLayout(LayoutKind.Sequential)] public struct P { public int x,y; }
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
 [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out R r);
 [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref P p);
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
 [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
 [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
 [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
 [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
 [DllImport("user32.dll")] public static extern void mouse_event(int f, int x, int y, int d, int e);
}
'@
}
[GW32]::SetProcessDPIAware() | Out-Null
$proc = Get-Process SOVIET64, SOVIET -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
if (-not $proc) { $script:GW = $null; return }
$h = $proc.MainWindowHandle
if ($Front -and [GW32]::GetForegroundWindow() -ne $h) {
    [GW32]::ShowWindow($h, 9) | Out-Null
    [GW32]::keybd_event(0x12, 0, 0, [UIntPtr]::Zero); [GW32]::keybd_event(0x12, 0, 2, [UIntPtr]::Zero)   # Alt tap: lets SetForegroundWindow work
    [GW32]::SetForegroundWindow($h) | Out-Null
    Start-Sleep -Milliseconds 400
}
$r = New-Object GW32+R; [GW32]::GetClientRect($h, [ref]$r) | Out-Null
$p = New-Object GW32+P; [GW32]::ClientToScreen($h, [ref]$p) | Out-Null
$script:GW = @{ X = $p.x; Y = $p.y; W = $r.r; H = $r.b; Hwnd = $h }
