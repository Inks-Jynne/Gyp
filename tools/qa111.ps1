param([string]$Scenario = "all")

# Gyp 1.0.11 QA: sidebar accent motion (ease-out slide + scale pulse, no spring
# overshoot), update-panel keyboard dismissal, and icon extraction health on the
# local installed targets. Uses an isolated GYP_DATA_DIR only.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "build\Release\Gyp.exe"
$docs = Join-Path $root "docs"
$tmpRoot = Join-Path $env:TEMP "gyp-qa111"
New-Item -ItemType Directory -Force -Path $docs, $tmpRoot | Out-Null
Get-Process Gyp -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 400
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
using System.Threading;
public class Qa111 {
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
  [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern IntPtr SendMessageTimeoutW(IntPtr h, uint m, IntPtr w, IntPtr l, uint flags, uint timeout, out IntPtr result);
  public static string Cls(IntPtr h) { var sb = new StringBuilder(256); GetClassNameW(h, sb, 256); return sb.ToString(); }
  public static IntPtr Find(uint pid, string cls, bool visible) {
    IntPtr found = IntPtr.Zero;
    EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p); if (p == pid && Cls(h) == cls && (!visible || IsWindowVisible(h))) { found = h; return false; } return true; }, IntPtr.Zero);
    return found;
  }
  public static IntPtr WaitClass(uint pid, string cls, int timeoutMs) {
    int waited = 0;
    while (waited <= timeoutMs) { IntPtr h = Find(pid, cls, true); if (h != IntPtr.Zero) return h; Thread.Sleep(40); waited += 40; }
    return IntPtr.Zero;
  }
  public static bool WaitGone(IntPtr h, int timeoutMs) {
    int waited = 0;
    while (waited <= timeoutMs) { if (!IsWindow(h)) return true; Thread.Sleep(40); waited += 40; }
    return !IsWindow(h);
  }
  public static bool Alive(IntPtr h, int timeoutMs) { IntPtr r; return SendMessageTimeoutW(h, 0, IntPtr.Zero, IntPtr.Zero, 2, (uint)timeoutMs, out r) != IntPtr.Zero; }
  public static IntPtr LP(int x, int y) { return (IntPtr)(((y & 0xFFFF) << 16) | (x & 0xFFFF)); }
  public static void PostLP(IntPtr h, uint m, int w, int x, int y) { PostMessageW(h, m, (IntPtr)w, LP(x,y)); }
  public static void ClickAt(IntPtr h, int x, int y) {
    PostLP(h, 0x0200, 0, x, y); Thread.Sleep(25);
    PostLP(h, 0x0201, 1, x, y); Thread.Sleep(25);
    PostLP(h, 0x0202, 0, x, y);
  }
}
"@

$script:fails = 0
$script:proc = $null
function Check([bool]$cond, [string]$what) {
  if ($cond) { Write-Output "PASS  $what" } else { Write-Output "FAIL  $what"; $script:fails++ }
}
function Write-Fixture([string]$name, [hashtable]$opts = @{}) {
  $dir = Join-Path $tmpRoot $name
  if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
  New-Item -ItemType Directory -Force -Path (Join-Path $dir "links"), (Join-Path $dir "icons") | Out-Null
  $themeMode = if ($opts.ContainsKey("themeMode")) { [int]$opts["themeMode"] } else { 1 }
  $style = if ($opts.ContainsKey("style")) { [int]$opts["style"] } else { 0 }
  $s = [ordered]@{
    hotkey = "Alt+Q"; hotkeyMods = 0; hotkeyVk = 0; hideAfterLaunch = $false; autoInstallUpdate = $false
    themeMode = $themeMode; hotkeyEnabled = $false; layoutVersion = 1; sidebarWidth = 0; style = $style; opacity = 100
    lastCategoryId = "c1"; nextCategoryId = 30; nextItemId = 300
    window = [ordered]@{ x = 100; y = 100; w = 720; h = 480 }
  }
  $cats = @()
  if ($opts.ContainsKey("categories")) {
    $cats = $opts["categories"]
  } else {
    for ($i = 0; $i -lt 9; $i++) { $cats += [ordered]@{ id = "c$($i+1)"; name = "分类 $($i+1)"; items = @() } }
    $cats[0].items = @([ordered]@{ id = "i1"; name = "记事本"; kind = "path"; target = "C:\Windows\System32\notepad.exe"; addedAt = 1 })
  }
  $doc = [ordered]@{ version = 1; settings = $s; categories = $cats }
  $json = $doc | ConvertTo-Json -Depth 12
  [IO.File]::WriteAllText((Join-Path $dir "data.json"), $json, (New-Object Text.UTF8Encoding($false)))
  return $dir
}
function Read-Data([string]$dir) { return (Get-Content (Join-Path $dir "data.json") -Raw -Encoding UTF8 | ConvertFrom-Json) }
function Launch([string]$dir) {
  if ($script:proc -and -not $script:proc.HasExited) { try { $script:proc.Kill(); $script:proc.WaitForExit(2000) | Out-Null } catch {} }
  $env:GYP_DATA_DIR = $dir
  $script:proc = Start-Process -FilePath $exe -PassThru
  Remove-Item Env:GYP_DATA_DIR -ErrorAction SilentlyContinue
  $h = [Qa111]::WaitClass([uint32]$script:proc.Id, "Gyp.MainWindow", 6000)
  if ($h -eq [IntPtr]::Zero) { throw "main window did not appear" }
  Start-Sleep -Milliseconds 450
  [void][Qa111]::SetWindowPos($h, [IntPtr]::Zero, 60, 60, 720, 480, 0x0004)
  Start-Sleep -Milliseconds 450
  return $h
}
function Stop-App {
  if ($script:proc -and -not $script:proc.HasExited) { try { $script:proc.Kill(); $script:proc.WaitForExit(2000) | Out-Null } catch {} }
  $script:proc = $null
  Start-Sleep -Milliseconds 250
}
function Capture-Window([IntPtr]$h, [string]$path) {
  [void][Qa111]::SetWindowPos($h, [IntPtr](-1), 0, 0, 0, 0, 0x0013)
  Start-Sleep -Milliseconds 220
  $r = New-Object Qa111+RECT; [void][Qa111]::GetWindowRect($h, [ref]$r)
  $w = $r.Right - $r.Left; $ht = $r.Bottom - $r.Top
  $bmp = New-Object System.Drawing.Bitmap($w, $ht)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($r.Left, $r.Top, 0, 0, (New-Object System.Drawing.Size($w, $ht)))
  $g.Dispose(); $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
  [void][Qa111]::SetWindowPos($h, [IntPtr](-2), 0, 0, 0, 0, 0x0013)
  return @{ left = $r.Left; top = $r.Top; width = $w; height = $ht }
}
function Open-Settings([IntPtr]$h, [uint32]$procId) {
  $cr = New-Object Qa111+RECT; [void][Qa111]::GetClientRect($h, [ref]$cr)
  $scale = $cr.Right / 720.0
  $bx = [int]($cr.Right - 69 * $scale); $by = [int](20 * $scale)
  [Qa111]::ClickAt($h, $bx, $by)
  $menu = [Qa111]::WaitClass($procId, "Gyp.PopupMenu", 2500)
  if ($menu -eq [IntPtr]::Zero) { return [IntPtr]::Zero }
  Start-Sleep -Milliseconds 150
  $mr = New-Object Qa111+RECT; [void][Qa111]::GetClientRect($menu, [ref]$mr)
  $mx = [int]($mr.Right / 2); $my = [int](16 * ($mr.Bottom / 56.0))
  [Qa111]::ClickAt($menu, $mx, $my)
  $panel = [Qa111]::WaitClass($procId, "Gyp.SettingsPanel", 3000)
  if ($panel -ne [IntPtr]::Zero) { Start-Sleep -Milliseconds 250 }
  return $panel
}
function Press-CheckUpdate([IntPtr]$panel) {
  $sr = New-Object Qa111+RECT; [void][Qa111]::GetClientRect($panel, [ref]$sr)
  $s = $sr.Right / 478.0
  [Qa111]::ClickAt($panel, [int]((22 + 48) * $s), [int]((426 + 15) * $s))
}
function Get-BarMetrics([string]$path, [int]$scanTop = 35, [int]$scanBottom = 430) {
  $b = New-Object System.Drawing.Bitmap($path)
  $minY = 9999; $maxY = -1
  for ($y = $scanTop; $y -lt $scanBottom; $y++) {
    for ($x = 7; $x -le 22; $x++) {
      $q = $b.GetPixel($x, $y)
      if (($q.B - $q.R) -gt 70 -and $q.B -gt 180) { if ($y -lt $minY) { $minY = $y }; if ($y -gt $maxY) { $maxY = $y } }
    }
  }
  $mid = [int](($minY + $maxY) / 2)
  $width = 0
  if ($maxY -ge $minY) {
    for ($x = 7; $x -le 22; $x++) { $q = $b.GetPixel($x, $mid); if (($q.B - $q.R) -gt 25 -and $q.B -gt 170) { $width++ } }
  }
  $b.Dispose()
  if ($maxY -lt $minY) { return @{ ok = $false } }
  return @{ ok = $true; top = $minY; bottom = $maxY; height = ($maxY - $minY + 1); center = (($minY + $maxY) / 2.0); width = $width; mid = $mid }
}

function Scenario-Motion {
  Write-Output "--- sidebar accent motion (ease-out slide + scale, no spring) ---"
  $dir = Write-Fixture "motion" @{ themeMode = 1; style = 0 }
  $h = Launch $dir; $procId = [uint32]$script:proc.Id
  # Start from the first row, far away from row 9 to observe a long slide.
  [Qa111]::ClickAt($h, 58, 66); Start-Sleep -Milliseconds 600
  $r = New-Object Qa111+RECT; [void][Qa111]::GetWindowRect($h, [ref]$r)
  $w = $r.Right - $r.Left; $ht = $r.Bottom - $r.Top
  [void][Qa111]::SetWindowPos($h, [IntPtr](-1), 0, 0, 0, 0, 0x0013); Start-Sleep -Milliseconds 250
  $dirFrames = Join-Path $tmpRoot "motion-frames"; if (Test-Path $dirFrames) { Remove-Item $dirFrames -Recurse -Force }; New-Item -ItemType Directory $dirFrames | Out-Null
  $sw = [Diagnostics.Stopwatch]::StartNew()
  [Qa111]::PostLP($h, 0x0200, 0, 58, 354); [Qa111]::PostLP($h, 0x0201, 1, 58, 354); Start-Sleep -Milliseconds 8; [Qa111]::PostLP($h, 0x0202, 0, 58, 354); $sw.Restart()
  $captured = @()
  for ($i = 0; $i -lt 36; $i++) {
    $bmp = New-Object System.Drawing.Bitmap($w, $ht); $g = [System.Drawing.Graphics]::FromImage($bmp); $g.CopyFromScreen($r.Left, $r.Top, 0, 0, (New-Object System.Drawing.Size($w, $ht))); $g.Dispose()
    $ms = $sw.ElapsedMilliseconds; $file = Join-Path $dirFrames ("f{0:D2}_{1:D4}ms.png" -f $i, $ms); $bmp.Save($file, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
    $captured += @{ file = $file; ms = $ms }
    $target = $i * 16; $wait = $target - $sw.ElapsedMilliseconds; if ($wait -gt 0) { Start-Sleep -Milliseconds $wait }
  }
  $sw.Stop()
  # Pixel analysis is deliberately done after capture: GetPixel on 36 bitmaps inside
  # the loop slowed the sample period from ~16 ms to ~180 ms.
  $samples = @()
  foreach ($fr in $captured) { $m = Get-BarMetrics $fr.file; if ($m.ok) { $m.ms = $fr.ms; $m.file = $fr.file; $samples += $m } }
  [void][Qa111]::SetWindowPos($h, [IntPtr](-2), 0, 0, 0, 0, 0x0013)
  $last = $samples[$samples.Count - 1]
  Check ($samples.Count -ge 12) "motion: captured the indicator in enough frames ($($samples.Count))"
  # Target row 8 (0-based) centre = 66 + 36*8 DIP -> bar range 346..361, centre 354.
  $targetCenter = 354.0
  $maxCenter = ($samples | Measure-Object -Property center -Maximum).Maximum
  $maxHeight = ($samples | Measure-Object -Property height -Maximum).Maximum
  $maxWidth = ($samples | Measure-Object -Property width -Maximum).Maximum
  $minHeight = ($samples | Measure-Object -Property height -Minimum).Minimum
  Check ($maxCenter -le ($targetCenter + 0.6)) "motion: bar never overshoots the target row (max centre $maxCenter vs target $targetCenter)"
  Check ($last.center -ge ($targetCenter - 0.6) -and $last.center -le ($targetCenter + 0.6)) "motion: bar settles on the target row centre ($($last.center))"
  Check ($last.height -eq 16 -and $last.width -eq 3) "motion: rest size restored to 3 x 16 DIP (got $($last.width) x $($last.height))"
  Check ($maxHeight -ge 19 -and $maxWidth -ge 4) "motion: bar visibly scales and stretches while moving (peak $maxWidth x $maxHeight px)"
  $monotonic = $true; for ($j = 1; $j -lt $samples.Count; $j++) { if ($samples[$j].center -lt $samples[$j-1].center - 0.75) { $monotonic = $false } }
  Check $monotonic "motion: bar centre moves monotonically toward the target (no oscillation)"
  $settled = $false; foreach ($s in $samples) { if ([math]::Abs($s.center - $targetCenter) -le 0.6 -and $s.ms -lt 800) { $settled = $true; break } }
  Check $settled "motion: bar reached the row within 800 ms"

  # Rapid switching: final selected row must be row 2 (c3) and the indicator must land there.
  [Qa111]::ClickAt($h, 58, 66); Start-Sleep -Milliseconds 420
  foreach ($row in @(8, 5, 7, 3, 6, 4, 2)) { [Qa111]::ClickAt($h, 58, (66 + 36 * $row)); Start-Sleep -Milliseconds 35 }
  Start-Sleep -Milliseconds 900
  Check ([Qa111]::Alive($h, 600)) "motion: window responsive after rapid category switching"
  $shot = Join-Path $dirFrames "rapid-final.png"; [void](Capture-Window $h $shot); $m2 = Get-BarMetrics $shot
  $row2Center = 66.0 + 36.0 * 2; if ($m2.ok) { $c2 = $m2.center } else { $c2 = -999 }
  Check ([math]::Abs($c2 - $row2Center) -le 0.75) "motion: after rapid switches the bar rests on the last selected row (centre $c2, expected $row2Center)"
  $d2 = Read-Data $dir
  Check ($d2.settings.lastCategoryId -eq "c3") "motion: rapid switching commits the final category (c3)"
  Copy-Item $shot (Join-Path $docs "qa111-accent-rapid-final.png") -Force

  # Compose a compact contact sheet for docs: rest start + early/mid/settled frames.
  $picks = @(0, 2, 4, 6, 8, 10, 12, 15, 20, 28)
  $pickFiles = @(); foreach ($p in $picks) { if ($p -lt $samples.Count) { $pickFiles += $samples[$p] } }
  $cw = 150; $ch = 420; $cols = $pickFiles.Count; $sheet = New-Object System.Drawing.Bitmap(($cw * $cols), ($ch + 24))
  $sg = [System.Drawing.Graphics]::FromImage($sheet); $sg.Clear([System.Drawing.Color]::FromArgb(30,30,36)); $font = New-Object System.Drawing.Font('Consolas', 11); $br = [System.Drawing.Brushes]::White
  for ($i = 0; $i -lt $pickFiles.Count; $i++) { $img = [System.Drawing.Image]::FromFile($pickFiles[$i].file); $src = New-Object System.Drawing.Rectangle(0, 25, $cw, $ch); $dst = New-Object System.Drawing.Rectangle(($i * $cw), 24, $cw, $ch); $sg.DrawImage($img, $dst, $src, [System.Drawing.GraphicsUnit]::Pixel); $img.Dispose(); $sg.DrawString(("$($pickFiles[$i].ms) ms"), $font, $br, ($i * $cw + 4), 3) }
  $sg.Dispose(); $sheet.Save((Join-Path $docs "qa111-accent-motion.png"), [System.Drawing.Imaging.ImageFormat]::Png); $sheet.Dispose()
  Write-Output ("SHOT qa111-accent-motion.png ($($pickFiles.Count) frames) / qa111-accent-rapid-final.png")
  Write-Output ("  bar peaks: width $maxWidth px, height $maxHeight px; rest: width $($last.width) px, height $($last.height) px")
  Stop-App
}

function Scenario-PanelKeys {
  Write-Output "--- update panel keyboard dismissal ---"
  $dir = Write-Fixture "panelkeys" @{ themeMode = 1; style = 0 }
  $h = Launch $dir; $procId = [uint32]$script:proc.Id
  foreach ($key in @(@{ name = "Esc"; vk = 0x1B }, @{ name = "Enter"; vk = 0x0D })) {
    $panel = Open-Settings $h $procId
    Check ($panel -ne [IntPtr]::Zero) "panelkeys: settings opens ($($key.name) case)"
    if ($panel -eq [IntPtr]::Zero) { break }
    Press-CheckUpdate $panel
    $up = [Qa111]::WaitClass($procId, "Gyp.UpdatePanel", 4000)
    Check ($up -ne [IntPtr]::Zero) "panelkeys: update panel opens from 检查更新 ($($key.name) case)"
    if ($up -eq [IntPtr]::Zero) { Stop-App; break }
    Start-Sleep -Milliseconds 350
    $vk = [int]$key.vk
    [Qa111]::PostLP($up, 0x0100, $vk, 0, 0)
    Check ([Qa111]::WaitGone($up, 1800)) "panelkeys: $($key.name) closes the update panel"
    Check ([Qa111]::Alive($h, 500)) "panelkeys: main window responsive after $($key.name) ($($key.name) case)"
    Start-Sleep -Milliseconds 300
  }
  Stop-App
}

function Scenario-Icons {
  Write-Output "--- real-target icon extraction health ---"
  $targets = @(
    @{ name = "Antigravity"; target = "D:\Gemini_DL\Gemini\Antigravity\Antigravity.exe" },
    @{ name = "Clash Verge"; target = "D:\ClashVerge_DL\Clash Verge\clash-verge.exe" },
    @{ name = "Typora"; target = "D:\Typora_DL\Typora 1.13\Typora_DownLoad\Typora\Typora.exe" },
    @{ name = "DeepSeek Harness"; target = "D:\DeepSeek_Harness_DL\DeepSeekHarness\DeepSeek Harness.exe" },
    @{ name = "Visual Studio Code"; target = "D:\VSCode_DL\Microsoft VS Code\Code.exe" },
    @{ name = "DeskBox"; target = "D:\DeskBox_DL\DeskBox\DeskBox.exe"; iconPath = "D:\DeskBox_DL\DeskBox\Assets\deskbox.ico" }
  )
  $items = @(); $n = 0
  foreach ($t in $targets) {
    if (Test-Path -LiteralPath $t.target) {
      $n++; $id = "i$($300 + $n)"
      $item = [ordered]@{ id = $id; name = $t.name; kind = "path"; target = $t.target; addedAt = 1 }
      if ($t.ContainsKey("iconPath") -and (Test-Path -LiteralPath $t.iconPath)) { $item.iconPath = $t.iconPath }
      $items += [ordered]@{ item = $item; id = $id; name = $t.name }
    }
  }
  if ($items.Count -eq 0) { Check $true "icons: no local test targets present on this machine (skipped)"; return }
  $dir = Write-Fixture "icons" @{ themeMode = 1; style = 0; categories = @([ordered]@{ id = "c1"; name = "图标检查"; items = @($items | ForEach-Object { $_.item }) }) }
  $h = Launch $dir; $procId = [uint32]$script:proc.Id
  $iconDir = Join-Path $dir "icons"
  $deadline = (Get-Date).AddSeconds(6)
  do { Start-Sleep -Milliseconds 150; $present = @($items | Where-Object { Test-Path (Join-Path $iconDir ($_.id + '@48.v2.png')) }) } while ($present.Count -lt $items.Count -and (Get-Date) -lt $deadline)
  foreach ($it in $items) {
    $file = Join-Path $iconDir ($it.id + '@48.v2.png')
    $ok = Test-Path $file
    Check $ok "icons: $($it.name) decoded to i...@48.v2.png"
    if ($ok) { $b = New-Object System.Drawing.Bitmap($file); $dim = ($b.Width -eq 48 -and $b.Height -eq 48); $b.Dispose(); Check $dim "icons: $($it.name) cache is 48 x 48" }
  }
  $old = @(Get-ChildItem $iconDir -Filter '*.png' | Where-Object { $_.Name -notlike '*@*.v2.png' })
  Check ($old.Count -eq 0) "icons: no legacy unversioned cache files are written"
  $clash = $items | Where-Object { $_.name -eq "Clash Verge" } | Select-Object -First 1
  if ($clash) {
    $b = New-Object System.Drawing.Bitmap((Join-Path $iconDir ($clash.id + '@48.v2.png')))
    $q1 = $b.GetPixel(12, 2); $q2 = $b.GetPixel(13, 2)
    Write-Output ("  Clash edge pixels: (12,2)=($($q1.R),$($q1.G),$($q1.B),a$($q1.A)) (13,2)=($($q2.R),$($q2.G),$($q2.B),a$($q2.A))")
    $b.Dispose()
    # The old decoder turned this alpha-27 edge into pure white (255,255,255). After the straight-alpha fix the anti-aliased edge keeps its pink hue.
    Check ($q1.A -lt 240 -and -not ($q1.R -ge 250 -and $q1.G -ge 250 -and $q1.B -ge 250)) "icons: Clash Verge dark/colored edge keeps its hue at low alpha (no white halo)"
    Check ($q2.A -gt $q1.A) "icons: Clash Verge edge alpha ramps smoothly from outside to inside"
  }
  Check ([Qa111]::Alive($h, 600)) "icons: window responsive with real app icons"
  Stop-App
}

if ($Scenario -eq "all" -or $Scenario -eq "motion") { Scenario-Motion }
if ($Scenario -eq "all" -or $Scenario -eq "panelkeys") { Scenario-PanelKeys }
if ($Scenario -eq "all" -or $Scenario -eq "icons") { Scenario-Icons }
if ($script:proc -and -not $script:proc.HasExited) { Stop-App }
Write-Output ("QA done, failures: " + $script:fails)
if ($script:fails -gt 0) { exit 1 }