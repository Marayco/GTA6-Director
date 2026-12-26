# Drives the game's window with real mouse and keyboard input (SendInput), for live tests.
#
#   scripts/drive.ps1 "at 800 400, rdown, key W 600, move 200 0, rup"
#
# The steps go in one quoted string: unquoted, PowerShell takes the commas for itself.
#
# Steps, separated by commas:
#   at <x> <y>          put the cursor at a point of the game window's client area
#   move <dx> <dy>      move the mouse by this much (relative, as a hand does), in small steps
#   ldown lup rdown rup mdown mup       a mouse button goes down or up
#   click | rclick | mclick             down and up, 60 ms apart
#   wheel <notches>     turn the wheel
#   key <name> [ms]     hold a key this long (default 70 ms): a letter, a digit, F1..F12, Space,
#                       Enter, Esc, Tab, Shift, Ctrl, Alt, Left, Right, Up, Down, Delete, Home, End
#   down <name> | up <name>             a key goes down or stays up
#   wait <ms>
[CmdletBinding(PositionalBinding = $false)]
param([Parameter(ValueFromRemainingArguments = $true)][string[]]$Steps, [int]$ProcessId, [string]$Name)

$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Drive {
  [StructLayout(LayoutKind.Sequential)] public struct MOUSEINPUT { public int dx, dy; public uint mouseData, dwFlags, time; public IntPtr extra; }
  [StructLayout(LayoutKind.Sequential)] public struct KEYBDINPUT { public ushort wVk, wScan; public uint dwFlags, time; public IntPtr extra; }
  [StructLayout(LayoutKind.Explicit)] public struct INPUT {
    [FieldOffset(0)] public uint type;
    [FieldOffset(8)] public MOUSEINPUT mi;
    [FieldOffset(8)] public KEYBDINPUT ki;
  }
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int x, y; }
  [DllImport("user32.dll", SetLastError = true)] public static extern uint SendInput(uint n, INPUT[] inputs, int size);
  public static int Sent, Refused, LastError;
  static void Send(INPUT[] one) {
    if (SendInput(1, one, Marshal.SizeOf(typeof(INPUT))) == 1) { ++Sent; } else { ++Refused; LastError = Marshal.GetLastWin32Error(); }
  }
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr window, ref POINT point);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr window);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern uint MapVirtualKeyW(uint code, uint type);
  public static void Mouse(uint flags, int dx, int dy, int data) {
    INPUT[] one = new INPUT[1];
    one[0].type = 0; one[0].mi.dx = dx; one[0].mi.dy = dy; one[0].mi.mouseData = (uint)data; one[0].mi.dwFlags = flags;
    Send(one);
  }
  public static void Key(ushort vk, bool down, bool extended) {
    INPUT[] one = new INPUT[1];
    one[0].type = 1; one[0].ki.wVk = vk; one[0].ki.wScan = (ushort)MapVirtualKeyW(vk, 0);
    one[0].ki.dwFlags = (down ? 0u : 2u) | (extended ? 1u : 0u);
    Send(one);
  }
}
'@

# The process with this id, or of this name; without either, the one that has the game in it.
if (-not $ProcessId -and -not $Name) {
  $status = & (Join-Path $PSScriptRoot 'gta6.ps1') status | ConvertFrom-Json
  if (-not $status.running) { throw $status.why }
  $ProcessId = $status.pid
}
$process = $(if ($ProcessId) { Get-Process -Id $ProcessId -ErrorAction SilentlyContinue } else { Get-Process $Name -ErrorAction SilentlyContinue }) |
  Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
if (-not $process) { throw 'the game has no window yet' }
$window = $process.MainWindowHandle
if ([Drive]::GetForegroundWindow() -ne $window) {
  [Drive]::Key(0x12, $true, $false); [Drive]::Key(0x12, $false, $false)  # Alt: lets this process bring a window forward
  [void][Drive]::SetForegroundWindow($window)
  Start-Sleep -Milliseconds 300
}

$keys = @{ SPACE = 0x20; ENTER = 0x0D; ESC = 0x1B; TAB = 0x09; SHIFT = 0x10; CTRL = 0x11; ALT = 0x12; LEFT = 0x25; UP = 0x26;
  RIGHT = 0x27; DOWN = 0x28; DELETE = 0x2E; HOME = 0x24; END = 0x23; BACKSPACE = 0x08; MINUS = 0xBD; PLUS = 0xBB }
function KeyCode([string]$name) {
  $upper = $name.ToUpperInvariant()
  if ($keys.ContainsKey($upper)) { return $keys[$upper] }
  if ($upper -match '^F(\d{1,2})$') { return 0x6F + [int]$Matches[1] }
  if ($upper.Length -eq 1) { return [int][char]$upper }
  throw "unknown key: $name"
}
function IsExtended([int]$code) { return $code -in 0x25, 0x26, 0x27, 0x28, 0x2E, 0x24, 0x23 }

foreach ($step in (($Steps -join ' ') -split ',')) {
  $w = @($step.Trim() -split '\s+' | Where-Object { $_ })
  if ($w.Count -eq 0) { continue }
  switch ($w[0]) {
    'at' {
      $p = New-Object Drive+POINT; $p.x = [int]$w[1]; $p.y = [int]$w[2]
      [void][Drive]::ClientToScreen($window, [ref]$p); [void][Drive]::SetCursorPos($p.x, $p.y)
      [Drive]::Mouse(0x0001, 0, 0, 0)
    }
    'move' {
      $dx = [int]$w[1]; $dy = [int]$w[2]; $n = [Math]::Max(1, [int]([Math]::Max([Math]::Abs($dx), [Math]::Abs($dy)) / 8))
      for ($i = 1; $i -le $n; $i++) {
        $x = [int]($dx * $i / $n) - [int]($dx * ($i - 1) / $n); $y = [int]($dy * $i / $n) - [int]($dy * ($i - 1) / $n)
        [Drive]::Mouse(0x0001, $x, $y, 0); Start-Sleep -Milliseconds 8
      }
    }
    'ldown' { [Drive]::Mouse(0x0002, 0, 0, 0) }
    'lup' { [Drive]::Mouse(0x0004, 0, 0, 0) }
    'rdown' { [Drive]::Mouse(0x0008, 0, 0, 0) }
    'rup' { [Drive]::Mouse(0x0010, 0, 0, 0) }
    'mdown' { [Drive]::Mouse(0x0020, 0, 0, 0) }
    'mup' { [Drive]::Mouse(0x0040, 0, 0, 0) }
    'click' { [Drive]::Mouse(0x0002, 0, 0, 0); Start-Sleep -Milliseconds 60; [Drive]::Mouse(0x0004, 0, 0, 0) }
    'rclick' { [Drive]::Mouse(0x0008, 0, 0, 0); Start-Sleep -Milliseconds 60; [Drive]::Mouse(0x0010, 0, 0, 0) }
    'mclick' { [Drive]::Mouse(0x0020, 0, 0, 0); Start-Sleep -Milliseconds 60; [Drive]::Mouse(0x0040, 0, 0, 0) }
    'wheel' { [Drive]::Mouse(0x0800, 0, 0, 120 * [int]$w[1]) }
    'key' {
      $code = KeyCode $w[1]; $ms = 70; if ($w.Count -gt 2) { $ms = [int]$w[2] }
      [Drive]::Key($code, $true, (IsExtended $code)); Start-Sleep -Milliseconds $ms; [Drive]::Key($code, $false, (IsExtended $code))
    }
    'down' { $code = KeyCode $w[1]; [Drive]::Key($code, $true, (IsExtended $code)) }
    'up' { $code = KeyCode $w[1]; [Drive]::Key($code, $false, (IsExtended $code)) }
    'wait' { Start-Sleep -Milliseconds ([int]$w[1]) }
    default { throw "unknown step: $step" }
  }
  Start-Sleep -Milliseconds 40
}
if ([Drive]::Refused) { Write-Output "drive: $([Drive]::Refused) of $([Drive]::Sent + [Drive]::Refused) inputs were refused (error $([Drive]::LastError))" }
