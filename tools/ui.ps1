# Tiny input + capture helpers used to drive the Gyp window in tests.
param(
  [string]$Action = "none",
  [int]$X = 0, [int]$Y = 0,
  [string]$Button = "left",
  [int]$Vk = 0,
  [string]$Text = "",
  [string]$Out = "artifacts/ui.png",
  [int]$WaitMs = 400
)

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public class TbUi {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
  [StructLayout(LayoutKind.Sequential)] public struct MOUSEIN { public int dx, dy, mouseData, dwFlags, time; public IntPtr extra; }
  [StructLayout(LayoutKind.Sequential)] public struct KEYIN { public ushort wVk, wScan; public int dwFlags, time; public IntPtr extra; }
  [StructLayout(LayoutKind.Sequential)] public struct INPUT { public int type; public MOUSEIN mi; public KEYIN ki; }
  public delegate bool EnumProc(IntPtr hWnd, IntPtr lParam);
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr lParam);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassNameW(IntPtr hWnd, StringBuilder sb, int max);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT rect);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(int flags, int dx, int dy, int data, IntPtr extra);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, int flags, IntPtr extra);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hWnd, IntPtr after, int x, int y, int cx, int cy, uint flags);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hWnd, int cmd);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
}
"@
[void][TbUi]::SetProcessDpiAwarenessContext([IntPtr]::new(-4))

function Get-TbWindow {
  $script:hwnd = [IntPtr]::Zero
  $cb = [TbUi+EnumProc]{ param($h,$l)
    $sb = New-Object System.Text.StringBuilder 256
    [void][TbUi]::GetClassNameW($h, $sb, 256)
    if ($sb.ToString() -eq "Gyp.MainWindow") { $script:hwnd = $h; return $false }
    return $true }
  [void][TbUi]::EnumWindows($cb, [IntPtr]::Zero)
  return $script:hwnd
}

function Grab([string]$path, [int]$x, [int]$y, [int]$w, [int]$h) {
  $bmp = New-Object System.Drawing.Bitmap($w, $h)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($x, $y, 0, 0, (New-Object System.Drawing.Size($w, $h)))
  $g.Dispose()
  if (-not [System.IO.Path]::IsPathRooted($path)) { $path = Join-Path (Get-Location) $path }
  $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
  $bmp.Dispose()
  Write-Output ("grab -> " + $path)
}

switch ($Action) {
  "click" {
    [void][TbUi]::SetCursorPos($X, $Y)
    Start-Sleep -Milliseconds 120
    if ($Button -eq "right") {
      [TbUi]::mouse_event(0x0008, 0,0,0, [IntPtr]::Zero)
      [TbUi]::mouse_event(0x0010, 0,0,0, [IntPtr]::Zero)
    } else {
      [TbUi]::mouse_event(0x0002, 0,0,0, [IntPtr]::Zero)
      [TbUi]::mouse_event(0x0004, 0,0,0, [IntPtr]::Zero)
    }
    Start-Sleep -Milliseconds $WaitMs
    Write-Output "clicked"
  }
  "move" {
    [void][TbUi]::SetCursorPos($X, $Y)
    Start-Sleep -Milliseconds $WaitMs
    Write-Output "moved"
  }
  "key" {
    [TbUi]::keybd_event([byte]$Vk, 0, 0, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 60
    [TbUi]::keybd_event([byte]$Vk, 0, 2, [IntPtr]::Zero)
    Start-Sleep -Milliseconds $WaitMs
    Write-Output "key"
  }
  "type" {
    foreach ($ch in $Text.ToCharArray()) {
      $code = [int][char]$ch
      [TbUi]::keybd_event(0, 0, 0, [IntPtr]::Zero) | Out-Null
      $hi = [byte]($code -shr 8); $lo = [byte]($code -band 0xFF)
      [TbUi]::keybd_event($lo, 0, 4, [IntPtr]::Zero)
      [TbUi]::keybd_event($lo, 0, 6, [IntPtr]::Zero)
      Start-Sleep -Milliseconds 40
    }
    Write-Output "typed"
  }
  "place" {
    $h = Get-TbWindow
    if ($h -eq [IntPtr]::Zero) { Write-Output "NO_WINDOW"; exit 1 }
    if (-not [TbUi]::IsWindowVisible($h)) { [void][TbUi]::ShowWindow($h, 5) }
    [void][TbUi]::SetWindowPos($h, [IntPtr]::Zero, $X, $Y, 720, 480, 0x0004)
    Start-Sleep -Milliseconds 300
    Write-Output ("placed at " + $X + "," + $Y)
  }
  "grab" { Grab $Out $X $Y 860 620 }
  "grabwin" {
    $h = Get-TbWindow
    $wr = New-Object TbUi+RECT; [void][TbUi]::GetWindowRect($h, [ref]$wr)
    Grab $Out $wr.Left $wr.Top ($wr.Right-$wr.Left) ($wr.Bottom-$wr.Top)
  }
  default { Write-Output "no action" }
}
