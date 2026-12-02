# Real-pointer verification: puts Gyp at a known place, on top, then
# hovers / right-clicks like a user would, capturing each state.
param(
  [string]$Action = "hover",
  [string]$Out = "artifacts/visual.png"
)
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public class TbVis {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
  public delegate bool EnumProc(IntPtr hWnd, IntPtr lParam);
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr lParam);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassNameW(IntPtr hWnd, StringBuilder sb, int max);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT rect);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hWnd, IntPtr after, int x, int y, int cx, int cy, uint flags);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(int flags, int dx, int dy, int data, IntPtr extra);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, int flags, IntPtr extra);
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr hWnd, ref POINT pt);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hWnd, int cmd);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
}
"@
[void][TbVis]::SetProcessDpiAwarenessContext([IntPtr]::new(-4))
$script:hwnd = [IntPtr]::Zero
$cb = [TbVis+EnumProc]{ param($h,$l)
  $sb = New-Object System.Text.StringBuilder 256
  [void][TbVis]::GetClassNameW($h, $sb, 256)
  if ($sb.ToString() -eq "Gyp.MainWindow") { $script:hwnd = $h; return $false }
  return $true }
[void][TbVis]::EnumWindows($cb, [IntPtr]::Zero)
$hwnd = $script:hwnd
if ($hwnd -eq [IntPtr]::Zero) { Write-Output "NO_WINDOW"; exit 1 }
if (-not [TbVis]::IsWindowVisible($hwnd)) { [void][TbVis]::ShowWindow($hwnd, 5); Start-Sleep -Milliseconds 300 }
[void][TbVis]::SetWindowPos($hwnd, [IntPtr]::new(-1), 80, 80, 720, 480, 0x0010)
Start-Sleep -Milliseconds 400

function Screen([int]$cx, [int]$cy) {
  $pt = New-Object TbVis+POINT; $pt.X = $cx; $pt.Y = $cy
  [void][TbVis]::ClientToScreen($hwnd, [ref]$pt)
  return $pt
}

function Capture([string]$path, [int]$pad) {
  $wr = New-Object TbVis+RECT; [void][TbVis]::GetWindowRect($hwnd, [ref]$wr)
  $x = $wr.Left - $pad; $y = $wr.Top - $pad
  $w = ($wr.Right - $wr.Left) + 2 * $pad; $h = ($wr.Bottom - $wr.Top) + 2 * $pad
  $bmp = New-Object System.Drawing.Bitmap($w, $h)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($x, $y, 0, 0, (New-Object System.Drawing.Size($w, $h)))
  $g.Dispose()
  if (-not [System.IO.Path]::IsPathRooted($path)) { $path = Join-Path (Get-Location) $path }
  $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
  $bmp.Dispose()
  Write-Output ("captured " + $w + "x" + $h + " -> " + $path)
}

switch ($Action) {
  "hover" {
    # 常用 tab, then hover the 2nd cell
    [void][TbVis]::SetCursorPos((Screen 60 68).X, (Screen 60 68).Y); Start-Sleep -Milliseconds 120
    [TbVis]::mouse_event(0x0002,0,0,0,[IntPtr]::Zero); [TbVis]::mouse_event(0x0004,0,0,0,[IntPtr]::Zero)
    Start-Sleep -Milliseconds 600
    $p = Screen 300 100
    [void][TbVis]::SetCursorPos($p.X, $p.Y)
    Start-Sleep -Milliseconds 700
    Capture $Out 0
  }
  "menu" {
    $p = Screen 300 100
    [void][TbVis]::SetCursorPos($p.X, $p.Y)
    Start-Sleep -Milliseconds 300
    [TbVis]::mouse_event(0x0008,0,0,0,[IntPtr]::Zero)
    [TbVis]::mouse_event(0x0010,0,0,0,[IntPtr]::Zero)
    Start-Sleep -Milliseconds 700
    Capture $Out 20
    [TbVis]::keybd_event(27,0,0,[IntPtr]::Zero); Start-Sleep -Milliseconds 60; [TbVis]::keybd_event(27,0,2,[IntPtr]::Zero)
  }
  "rename" {
    $p = Screen 300 100
    [void][TbVis]::SetCursorPos($p.X, $p.Y)
    Start-Sleep -Milliseconds 300
    [TbVis]::keybd_event(39,0,0,[IntPtr]::Zero); [TbVis]::keybd_event(39,0,2,[IntPtr]::Zero)
    Start-Sleep -Milliseconds 150
    [TbVis]::keybd_event(113,0,0,[IntPtr]::Zero); [TbVis]::keybd_event(113,0,2,[IntPtr]::Zero)
    Start-Sleep -Milliseconds 700
    Capture $Out 0
  }
  "release" {
    [void][TbVis]::SetWindowPos($hwnd, [IntPtr]::new(-2), 0,0,0,0, 0x0013)
    [void][TbVis]::SetCursorPos(20, 900)
    Write-Output "released"
  }
}
