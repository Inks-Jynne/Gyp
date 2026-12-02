# Drives the Gyp window through posted messages (no real mouse on the
# user's desktop) and captures results. Coordinates are client pixels.
param(
  [string]$Action = "none",
  [int]$X = 0, [int]$Y = 0,
  [int]$X2 = 0, [int]$Y2 = 0,
  [int]$Vk = 0,
  [string]$Out = "artifacts/msg.png",
  [int]$Delta = -120,
  [int]$Width = 0,
  [int]$Height = 0,
  [int]$WaitMs = 500,
  [switch]$KeepOnTop
)

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public class TbMsg {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
  public delegate bool EnumProc(IntPtr hWnd, IntPtr lParam);
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr lParam);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassNameW(IntPtr hWnd, StringBuilder sb, int max);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT rect);
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hWnd, out RECT rect);
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr hWnd, ref POINT pt);
  [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr hWnd, uint msg, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern IntPtr SendMessageW(IntPtr hWnd, uint msg, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hWnd, IntPtr after, int x, int y, int cx, int cy, uint flags);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hWnd, int cmd);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, int flags, IntPtr extra);
  [DllImport("user32.dll")] public static extern IntPtr GetFocus();
}
"@
[void][TbMsg]::SetProcessDpiAwarenessContext([IntPtr]::new(-4))

$script:hwnd = [IntPtr]::Zero
$cb = [TbMsg+EnumProc]{ param($h,$l)
  $sb = New-Object System.Text.StringBuilder 256
  [void][TbMsg]::GetClassNameW($h, $sb, 256)
  if ($sb.ToString() -eq "Gyp.MainWindow") { $script:hwnd = $h; return $false }
  return $true }
[void][TbMsg]::EnumWindows($cb, [IntPtr]::Zero)
if ($script:hwnd -eq [IntPtr]::Zero) { Write-Output "NO_WINDOW"; exit 1 }
$hwnd = $script:hwnd

function LParam([int]$a, [int]$b) { return [IntPtr](($b -shl 16) -bor ($a -band 0xFFFF)) }

function GrabWindow([string]$path) {
  if (-not [TbMsg]::IsWindowVisible($hwnd)) { [void][TbMsg]::ShowWindow($hwnd, 5); Start-Sleep -Milliseconds 250 }
  $wr = New-Object TbMsg+RECT; [void][TbMsg]::GetWindowRect($hwnd, [ref]$wr)
  if (-not $KeepOnTop) { [void][TbMsg]::SetWindowPos($hwnd, [IntPtr]::new(-1), 0,0,0,0, 0x0013) }
  Start-Sleep -Milliseconds 350
  $w = $wr.Right - $wr.Left; $h = $wr.Bottom - $wr.Top
  $bmp = New-Object System.Drawing.Bitmap($w, $h)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($wr.Left, $wr.Top, 0, 0, (New-Object System.Drawing.Size($w, $h)))
  $g.Dispose()
  if (-not [System.IO.Path]::IsPathRooted($path)) { $path = Join-Path (Get-Location) $path }
  $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
  $bmp.Dispose()
  if (-not $KeepOnTop) { [void][TbMsg]::SetWindowPos($hwnd, [IntPtr]::new(-2), 0,0,0,0, 0x0013) }
  Write-Output ("captured -> " + $path)
}

switch ($Action) {
  "move" {
    [void][TbMsg]::PostMessageW($hwnd, 0x0200, [IntPtr]::Zero, (LParam $X $Y))
    Start-Sleep -Milliseconds $WaitMs
    Write-Output "moved"
  }
  "click" {
    [void][TbMsg]::PostMessageW($hwnd, 0x0200, [IntPtr]::Zero, (LParam $X $Y))
    Start-Sleep -Milliseconds 80
    [void][TbMsg]::PostMessageW($hwnd, 0x0201, [IntPtr]::new(1), (LParam $X $Y))
    Start-Sleep -Milliseconds 80
    [void][TbMsg]::PostMessageW($hwnd, 0x0202, [IntPtr]::Zero, (LParam $X $Y))
    Start-Sleep -Milliseconds $WaitMs
    Write-Output "clicked"
  }
  "rclick" {
    [void][TbMsg]::PostMessageW($hwnd, 0x0200, [IntPtr]::Zero, (LParam $X $Y))
    Start-Sleep -Milliseconds 80
    [void][TbMsg]::PostMessageW($hwnd, 0x0204, [IntPtr]::new(2), (LParam $X $Y))
    Start-Sleep -Milliseconds $WaitMs
    Write-Output "right-clicked"
  }
  "drag" {
    [void][TbMsg]::PostMessageW($hwnd, 0x0200, [IntPtr]::Zero, (LParam $X $Y))
    Start-Sleep -Milliseconds 80
    [void][TbMsg]::PostMessageW($hwnd, 0x0201, [IntPtr]::new(1), (LParam $X $Y))
    Start-Sleep -Milliseconds 100
    for ($i = 1; $i -le 8; $i++) {
      $cx = [int]($X + ($X2 - $X) * $i / 8)
      $cy = [int]($Y + ($Y2 - $Y) * $i / 8)
      [void][TbMsg]::PostMessageW($hwnd, 0x0200, [IntPtr]::new(1), (LParam $cx $cy))
      Start-Sleep -Milliseconds 60
    }
    [void][TbMsg]::PostMessageW($hwnd, 0x0202, [IntPtr]::Zero, (LParam $X2 $Y2))
    Start-Sleep -Milliseconds $WaitMs
    Write-Output "dragged"
  }
  "key" {
    [void][TbMsg]::PostMessageW($hwnd, 0x0100, [IntPtr]::new([int]$Vk), [IntPtr]::Zero)
    Start-Sleep -Milliseconds 60
    [void][TbMsg]::PostMessageW($hwnd, 0x0101, [IntPtr]::new([int]$Vk), [IntPtr]::Zero)
    Start-Sleep -Milliseconds $WaitMs
    Write-Output ("key " + $Vk)
  }
  "wheel" {
    [void][TbMsg]::PostMessageW($hwnd, 0x0200, [IntPtr]::Zero, (LParam $X $Y))
    $pt = New-Object TbMsg+POINT; $pt.X = $X; $pt.Y = $Y
    [void][TbMsg]::ClientToScreen($hwnd, [ref]$pt)
    $wp = [IntPtr](($Delta -band 0xFFFF) -shl 16)
    [void][TbMsg]::PostMessageW($hwnd, 0x020A, $wp, (LParam $pt.X $pt.Y))
    Start-Sleep -Milliseconds $WaitMs
    Write-Output "wheel"
  }
  "resize" {
    [void][TbMsg]::SetWindowPos($hwnd, [IntPtr]::Zero, 0, 0, $Width, $Height, 0x0002 -bor 0x0004)
    Start-Sleep -Milliseconds 400
    $cr = New-Object TbMsg+RECT; [void][TbMsg]::GetClientRect($hwnd, [ref]$cr)
    Write-Output ("resized client=" + $cr.Right + "x" + $cr.Bottom)
  }
  "capture" { GrabWindow $Out }
  "show" { [void][TbMsg]::ShowWindow($hwnd, 5); Start-Sleep -Milliseconds 200; Write-Output "shown" }
  "grabarea" {
    $bmp = New-Object System.Drawing.Bitmap($Width, $Height)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($X, $Y, 0, 0, (New-Object System.Drawing.Size($Width, $Height)))
    $g.Dispose()
    $path = $Out
    if (-not [System.IO.Path]::IsPathRooted($path)) { $path = Join-Path (Get-Location) $path }
    $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    Write-Output ("grabarea -> " + $path)
  }
  "esc" {
    [TbMsg]::keybd_event(27, 0, 0, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 60
    [TbMsg]::keybd_event(27, 0, 2, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 250
    Write-Output "esc"
  }
  "state" {
    $cr = New-Object TbMsg+RECT; [void][TbMsg]::GetClientRect($hwnd, [ref]$cr)
    Write-Output ("hwnd=" + $hwnd + " visible=" + [TbMsg]::IsWindowVisible($hwnd) + " client=" + $cr.Right + "x" + $cr.Bottom)
  }
  default { Write-Output "no action" }
}
