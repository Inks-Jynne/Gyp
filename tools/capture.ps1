# Saves a PNG of the Gyp window (real on-screen pixels, DPI aware).
# Usage: powershell -File tools/capture.ps1 -Out artifacts/shot.png [-Resize 720x480]
param(
  [string]$Out = "artifacts/shot.png",
  [string]$Size = "",
  [int]$WaitMs = 700,
  [switch]$NoTopmost
)

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public class TbCapture {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
  public delegate bool EnumProc(IntPtr hWnd, IntPtr lParam);
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr lParam);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassNameW(IntPtr hWnd, StringBuilder sb, int max);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT rect);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
  [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr hWnd);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hWnd, int cmd);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hWnd, IntPtr after, int x, int y, int cx, int cy, uint flags);
}
"@
[void][TbCapture]::SetProcessDpiAwarenessContext([IntPtr]::new(-4))

$hwnd = [IntPtr]::Zero
$cb = [TbCapture+EnumProc]{ param($h,$l)
  $sb = New-Object System.Text.StringBuilder 256
  [void][TbCapture]::GetClassNameW($h, $sb, 256)
  if ($sb.ToString() -eq "Gyp.MainWindow") { $script:hwnd = $h; return $false }
  return $true }
[void][TbCapture]::EnumWindows($cb, [IntPtr]::Zero)
if ($hwnd -eq [IntPtr]::Zero) { Write-Output "NO_WINDOW"; exit 1 }

if ([TbCapture]::IsIconic($hwnd)) { [void][TbCapture]::ShowWindow($hwnd, 9) }
if (-not [TbCapture]::IsWindowVisible($hwnd)) { [void][TbCapture]::ShowWindow($hwnd, 5) }
if ($Size) {
  $parts = $Size.Split("x")
  $w0 = [int]$parts[0]; $h0 = [int]$parts[1]
  [void][TbCapture]::SetWindowPos($hwnd, [IntPtr]::Zero, 200, 120, $w0, $h0, 0x0004)
}
if (-not $NoTopmost) {
  [void][TbCapture]::SetWindowPos($hwnd, [IntPtr]::new(-1), 0,0,0,0, (0x0001 -bor 0x0002 -bor 0x0010))
}
Start-Sleep -Milliseconds $WaitMs

$wr = New-Object TbCapture+RECT
[void][TbCapture]::GetWindowRect($hwnd, [ref]$wr)
$w = $wr.Right - $wr.Left
$h = $wr.Bottom - $wr.Top
$bmp = New-Object System.Drawing.Bitmap($w, $h)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.CopyFromScreen($wr.Left, $wr.Top, 0, 0, (New-Object System.Drawing.Size($w, $h)))
$g.Dispose()
if (-not [System.IO.Path]::IsPathRooted($Out)) { $Out = Join-Path (Get-Location) $Out }
$bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
if (-not $NoTopmost) {
  [void][TbCapture]::SetWindowPos($hwnd, [IntPtr]::new(-2), 0,0,0,0, (0x0001 -bor 0x0002 -bor 0x0010))
}
Write-Output ("captured " + $w + "x" + $h + " -> " + $Out)
