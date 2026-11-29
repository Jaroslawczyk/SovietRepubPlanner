# Types text into the game as hardware scan codes (DirectInput sees them), only while the game window is in front.
# Letters, digits, space, '.', ',' and '-'; uppercase with Shift. Usage: tools\typekeys.ps1 -Text "Abc 123" [-Backspace 2]
param([string]$Text = "", [int]$Backspace = 0)
Add-Type @"
using System; using System.Runtime.InteropServices; using System.Text;
public static class KB {
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
}
"@
$sb = New-Object System.Text.StringBuilder 256
[void][KB]::GetWindowText([KB]::GetForegroundWindow(), $sb, 256)
if (-not $sb.ToString().StartsWith("Workers")) { "game is not in front ('$($sb.ToString())') - nothing typed"; exit 1 }
$scan = @{ 'a'=0x1E;'b'=0x30;'c'=0x2E;'d'=0x20;'e'=0x12;'f'=0x21;'g'=0x22;'h'=0x23;'i'=0x17;'j'=0x24;'k'=0x25;'l'=0x26;'m'=0x32;
  'n'=0x31;'o'=0x18;'p'=0x19;'q'=0x10;'r'=0x13;'s'=0x1F;'t'=0x14;'u'=0x16;'v'=0x2F;'w'=0x11;'x'=0x2D;'y'=0x15;'z'=0x2C;
  '1'=0x02;'2'=0x03;'3'=0x04;'4'=0x05;'5'=0x06;'6'=0x07;'7'=0x08;'8'=0x09;'9'=0x0A;'0'=0x0B;' '=0x39;'.'=0x34;','=0x33;'-'=0x0C }
function Press([int]$sc) { [KB]::keybd_event(0, [byte]$sc, 0x8, [UIntPtr]::Zero); Start-Sleep -Milliseconds 60; [KB]::keybd_event(0, [byte]$sc, 0xA, [UIntPtr]::Zero); Start-Sleep -Milliseconds 60 }
foreach ($ch in $Text.ToCharArray()) {
  $low = [string]$ch; $low = $low.ToLower()
  if (-not $scan.ContainsKey($low)) { continue }
  $up = [char]::IsUpper($ch)
  if ($up) { [KB]::keybd_event(0, 0x2A, 0x8, [UIntPtr]::Zero); Start-Sleep -Milliseconds 40 }
  Press $scan[$low]
  if ($up) { [KB]::keybd_event(0, 0x2A, 0xA, [UIntPtr]::Zero); Start-Sleep -Milliseconds 40 }
}
for ($i = 0; $i -lt $Backspace; $i++) { Press 0x0E }
"typed"
