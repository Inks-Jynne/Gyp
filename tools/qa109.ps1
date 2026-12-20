param([string]$Scenario = "all")

# Gyp 1.0.9 brand-mark QA: launch the built exe against isolated data, capture the
# title bar in every theme plus the About box and the update panel, and check that
# the layered-glass mark actually rendered in the classic light mode.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "build\Release\Gyp.exe"
$docs = Join-Path $root "docs"
$tmpRoot = Join-Path $env:TEMP "gyp-qa109"
New-Item -ItemType Directory -Force -Path $docs | Out-Null
Get-Process Gyp -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 400

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
using System.Threading;
public class Qa109 {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassNameW(IntPtr h, StringBuilder sb, int n);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x,int y,int cx,int cy,uint flags);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
  public static string Cls(IntPtr h) { var sb = new StringBuilder(256); GetClassNameW(h, sb, 256); return sb.ToString(); }
  public static IntPtr Find(uint pid, string cls, bool visible) {
    IntPtr found = IntPtr.Zero;
    EnumWindows((h, l) => {
      uint p; GetWindowThreadProcessId(h, out p);
      if (p == pid && Cls(h) == cls && (!visible || IsWindowVisible(h))) { found = h; return false; }
      return true;
    }, IntPtr.Zero);
    return found;
  }
  public static IntPtr WaitClass(uint pid, string cls, int timeoutMs) {
    int waited = 0;
    while (waited <= timeoutMs) {
      IntPtr h = Find(pid, cls, true);
      if (h != IntPtr.Zero) return h;
      Thread.Sleep(50); waited += 50;
    }
    return IntPtr.Zero;
  }
  public static bool WaitGone(IntPtr h, int timeoutMs) {
    int waited = 0;
    while (waited <= timeoutMs) { if (!IsWindow(h)) return true; Thread.Sleep(50); waited += 50; }
    return !IsWindow(h);
  }
  public static IntPtr LP(int x, int y) { return (IntPtr)(((y & 0xFFFF) << 16) | (x & 0xFFFF)); }
  public static void Post(IntPtr h, uint m, int w, int l) { PostMessageW(h, m, (IntPtr)w, (IntPtr)l); }
  public static void PostLP(IntPtr h, uint m, int w, int x, int y) { PostMessageW(h, m, (IntPtr)w, LP(x,y)); }
}
"@

$script:fails = 0
$script:proc = $null
function Check([bool]$cond, [string]$what) {
  if ($cond) { Write-Output "PASS  $what" } else { Write-Output "FAIL  $what"; $script:fails++ }
}
function New-Model([int]$themeMode, [int]$style) {
  $items = @()
  for ($i = 1; $i -le 8; $i++) {
    $items += [ordered]@{ id = "i$i"; name = ("文档-Item{0:D2}" -f $i); kind = "path"; target = "C:\Windows\System32\notepad.exe"; addedAt = 1 }
  }
  $cats = @(
    [ordered]@{ id = "c1"; name = "常用工具"; items = $items },
    [ordered]@{ id = "c2"; name = "设计素材"; items = @([ordered]@{ id = "i20"; name = "画图"; kind = "path"; target = "C:\Windows\System32\mspaint.exe"; addedAt = 1 }) },
    [ordered]@{ id = "c3"; name = "开发工具"; items = @() }
  )
  return [ordered]@{
    version = 1
    settings = [ordered]@{
      hotkey = "Alt+Q"; hotkeyMods = 0; hotkeyVk = 0; hideAfterLaunch = $false; autoInstallUpdate = $false
      themeMode = $themeMode; hotkeyEnabled = $false; layoutVersion = 1; sidebarWidth = 0; style = $style; opacity = 100
      lastCategoryId = "c1"; nextCategoryId = 4; nextItemId = 100
      window = [ordered]@{ x = 100; y = 100; w = 720; h = 480 }
    }
    categories = $cats
  }
}
function New-Fixture([string]$name, [int]$themeMode, [int]$style) {
  $dir = Join-Path $tmpRoot $name
  if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
  New-Item -ItemType Directory -Force -Path (Join-Path $dir "links"), (Join-Path $dir "icons") | Out-Null
  $json = (New-Model $themeMode $style) | ConvertTo-Json -Depth 12
  [IO.File]::WriteAllText((Join-Path $dir "data.json"), $json, (New-Object Text.UTF8Encoding($false)))
  return $dir
}
function Launch([string]$dir) {
  if ($script:proc -and -not $script:proc.HasExited) { try { $script:proc.Kill(); $script:proc.WaitForExit(2000) | Out-Null } catch {} }
  $env:GYP_DATA_DIR = $dir
  $script:proc = Start-Process -FilePath $exe -PassThru
  Remove-Item Env:GYP_DATA_DIR -ErrorAction SilentlyContinue
  $h = [Qa109]::WaitClass([uint32]$script:proc.Id, "Gyp.MainWindow", 6000)
  if ($h -eq [IntPtr]::Zero) { throw "main window did not appear" }
  Start-Sleep -Milliseconds 450
  [void][Qa109]::SetWindowPos($h, [IntPtr]::Zero, 60, 60, 720, 480, 0x0004)
  Start-Sleep -Milliseconds 450
  return $h
}
function Stop-App {
  if ($script:proc -and -not $script:proc.HasExited) { try { $script:proc.Kill(); $script:proc.WaitForExit(2000) | Out-Null } catch {} }
  $script:proc = $null
  Start-Sleep -Milliseconds 250
}
function Save-Screen([IntPtr]$h, [string]$name, [int]$cy = -1) {
  # Capture a window rectangle (whole window) and optionally crop the top cy pixels.
  [void][Qa109]::SetForegroundWindow($h)
  [void][Qa109]::SetWindowPos($h, [IntPtr](-1), 0, 0, 0, 0, 0x0013)
  Start-Sleep -Milliseconds 450
  $r = New-Object Qa109+RECT; [void][Qa109]::GetWindowRect($h, [ref]$r)
  $w = $r.Right - $r.Left; $ht = $r.Bottom - $r.Top
  if ($cy -gt 0 -and $cy -lt $ht) { $ht = $cy }
  $bmp = New-Object System.Drawing.Bitmap($w, $ht)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($r.Left, $r.Top, 0, 0, (New-Object System.Drawing.Size($w, $ht)))
  $g.Dispose()
  $path = Join-Path $docs $name
  $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
  [void][Qa109]::SetWindowPos($h, [IntPtr](-2), 0, 0, 0, 0, 0x0013)
  Write-Output "SHOT $name ($w x $ht)"
}
function Colorful([string]$name, [int]$x0, [int]$y0, [int]$w, [int]$h, [int]$threshold = 10) {
  $bmp = [System.Drawing.Bitmap]::FromFile((Join-Path $docs $name))
  $count = 0
  for ($y = $y0; $y -lt [Math]::Min($bmp.Height, $y0 + $h); $y++) {
    for ($x = $x0; $x -lt [Math]::Min($bmp.Width, $x0 + $w); $x++) {
      $c = $bmp.GetPixel($x, $y)
      $mx = [Math]::Max($c.R, [Math]::Max($c.G, $c.B)); $mn = [Math]::Min($c.R, [Math]::Min($c.G, $c.B))
      if (($mx - $mn) -ge $threshold) { $count++ }
    }
  }
  $bmp.Dispose()
  return $count
}

$themes = @(
  @{ name = "classic-light"; mode = 1; style = 0 },
  @{ name = "classic-dark"; mode = 2; style = 0 },
  @{ name = "glass-light"; mode = 1; style = 1 },
  @{ name = "glass-dark"; mode = 2; style = 1 },
  @{ name = "lavender-light"; mode = 1; style = 2 },
  @{ name = "lavender-dark"; mode = 2; style = 2 },
  @{ name = "jelly-light"; mode = 1; style = 3 },
  @{ name = "jelly-dark"; mode = 2; style = 3 }
)

if ($Scenario -eq "all" -or $Scenario -eq "themes") {
  Write-Output "--- title bar in every theme ---"
  foreach ($t in $themes) {
    $dir = New-Fixture ("theme-" + $t.name) $t.mode $t.style
    $h = Launch $dir
    Start-Sleep -Milliseconds 400
    Save-Screen $h ("qa109-title-" + $t.name + ".png") 60
    if ($t.name -eq "classic-light") {
      $n = Colorful "qa109-title-classic-light.png" 8 6 34 34 10
      Check ($n -gt 20) "classic light title bar carries the coloured mark ($n chromatic pixels in the 34x34 mark area)"
    }
    if ($t.name -eq "classic-dark") {
      $n = Colorful "qa109-title-classic-dark.png" 8 6 34 34 10
      Check ($n -gt 20) "classic dark title bar carries the coloured mark ($n chromatic pixels)"
    }
    Stop-App
  }
}

if ($Scenario -eq "all" -or $Scenario -eq "dialogs") {
  Write-Output "--- About box and update panel ---"
  foreach ($t in @(@{ name = "light"; mode = 1; style = 0 }, @{ name = "dark"; mode = 2; style = 2 })) {
    $dir = New-Fixture ("dialogs-" + $t.name) $t.mode $t.style
    $h = Launch $dir
    $procId = [uint32]$script:proc.Id
    $cr = New-Object Qa109+RECT; [void][Qa109]::GetClientRect($h, [ref]$cr)
    # Title-bar "..." (button 1) at right - 1.5 caption widths (46 DIP), y = 20 DIP.
    $scale = $cr.Right / 720.0
    $bx = [int]($cr.Right - 69 * $scale); $by = [int](20 * $scale)
    [Qa109]::PostLP($h, 0x0200, 0, $bx, $by); [Qa109]::PostLP($h, 0x0201, 1, $bx, $by); Start-Sleep -Milliseconds 60; [Qa109]::PostLP($h, 0x0202, 0, $bx, $by)
    $menu = [Qa109]::WaitClass($procId, "Gyp.PopupMenu", 2500)
    Check ($menu -ne [IntPtr]::Zero) "$($t.name): title menu opens"
    if ($menu -eq [IntPtr]::Zero) { Stop-App; continue }
    Start-Sleep -Milliseconds 150
    $mr = New-Object Qa109+RECT; [void][Qa109]::GetClientRect($menu, [ref]$mr)
    # Two rows: 设置 (id 700) then 关于 (id 701); row 1 centre is at 40 DIP * scale.
    $mx = [int]($mr.Right / 2); $my = [int](40 * ($mr.Bottom / 56.0))
    [Qa109]::PostLP($menu, 0x0200, 0, $mx, $my); Start-Sleep -Milliseconds 80; [Qa109]::PostLP($menu, 0x0200, 0, $mx, $my); Start-Sleep -Milliseconds 40
    [Qa109]::PostLP($menu, 0x0201, 1, $mx, $my); Start-Sleep -Milliseconds 60; [Qa109]::PostLP($menu, 0x0202, 0, $mx, $my)
    $about = [Qa109]::WaitClass($procId, "Gyp.AboutBox", 3000)
    Check ($about -ne [IntPtr]::Zero) "$($t.name): About box opens from the title menu"
    if ($about -ne [IntPtr]::Zero) {
      Start-Sleep -Milliseconds 500
      Save-Screen $about ("qa109-about-" + $t.name + ".png")
      if ($t.name -eq "light") {
        $n = Colorful ("qa109-about-light.png") 20 20 44 44 10
        Check ($n -gt 25) "About box draws the layered-glass mark ($n chromatic pixels in the 44x44 header mark area)"
      }
      [Qa109]::Post($about, 0x0100, 0x1B, 0); Start-Sleep -Milliseconds 350
      Check ([Qa109]::IsWindowVisible($h)) "main window still visible after closing About"
    }

    # Settings -> 检查更新 -> update panel
    [Qa109]::PostLP($h, 0x0200, 0, $bx, $by); [Qa109]::PostLP($h, 0x0201, 1, $bx, $by); Start-Sleep -Milliseconds 60; [Qa109]::PostLP($h, 0x0202, 0, $bx, $by)
    $menu = [Qa109]::WaitClass($procId, "Gyp.PopupMenu", 2500)
    if ($menu -ne [IntPtr]::Zero) {
      Start-Sleep -Milliseconds 150
      [void][Qa109]::GetClientRect($menu, [ref]$mr)
      $mx = [int]($mr.Right / 2); $my = [int](16 * ($mr.Bottom / 56.0))
      [Qa109]::PostLP($menu, 0x0200, 0, $mx, $my); Start-Sleep -Milliseconds 80
      [Qa109]::PostLP($menu, 0x0201, 1, $mx, $my); Start-Sleep -Milliseconds 60; [Qa109]::PostLP($menu, 0x0202, 0, $mx, $my)
      $settings = [Qa109]::WaitClass($procId, "Gyp.SettingsPanel", 3000)
      Check ($settings -ne [IntPtr]::Zero) "$($t.name): settings panel opens"
      if ($settings -ne [IntPtr]::Zero) {
        Start-Sleep -Milliseconds 350
        # 检查更新 slot: x 22..118, y 426..456 DIP in a 478 DIP wide/tall panel.
        $sr = New-Object Qa109+RECT; [void][Qa109]::GetClientRect($settings, [ref]$sr)
        $s = $sr.Right / 478.0
        $cx = [int]((22 + 48) * $s); $cy = [int]((426 + 15) * $s)
        [Qa109]::PostLP($settings, 0x0200, 0, $cx, $cy); [Qa109]::PostLP($settings, 0x0201, 1, $cx, $cy); Start-Sleep -Milliseconds 100; [Qa109]::PostLP($settings, 0x0202, 0, $cx, $cy)
        $panel = [Qa109]::WaitClass($procId, "Gyp.UpdatePanel", 4000)
        Check ($panel -ne [IntPtr]::Zero) "$($t.name): update panel opens from 检查更新"
        if ($panel -ne [IntPtr]::Zero) {
          Start-Sleep -Milliseconds 900
          Save-Screen $panel ("qa109-update-" + $t.name + ".png")
          if ($t.name -eq "light") {
            $ur = New-Object Qa109+RECT; [void][Qa109]::GetClientRect($panel, [ref]$ur)
            $n = Colorful ("qa109-update-light.png") ([int]($ur.Right / 2 - 45)) 40 90 80 10
            Check ($n -gt 40) "update panel draws the layered-glass mark ($n chromatic pixels in the header mark area)"
          }
          # Esc is handled through IsDialogMessageW -> WM_COMMAND IDCANCEL.
          [Qa109]::Post($panel, 0x0100, 0x1B, 0)
          Check ([Qa109]::WaitGone($panel, 1500)) "$($t.name): Esc closes the update panel"
          Check ([Qa109]::IsWindowVisible($h)) "main window still visible after closing the update panel"
        }
      }
    }
    Stop-App
  }
}

if ($script:proc -and -not $script:proc.HasExited) { Stop-App }
Write-Output ("QA done, failures: " + $script:fails)
if ($script:fails -gt 0) { exit 1 }
