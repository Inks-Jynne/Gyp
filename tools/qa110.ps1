param([string]$Scenario = "all")

# Gyp 1.0.10 shortcut icon size QA. Isolated GYP_DATA_DIR only; never touches
# the user's %APPDATA%\Gyp. Drives the built exe through posted window messages.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "build\Release\Gyp.exe"
$docs = Join-Path $root "docs"
$tmpRoot = Join-Path $env:TEMP "gyp-qa110"
New-Item -ItemType Directory -Force -Path $docs, $tmpRoot | Out-Null
Get-Process Gyp -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 400

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
using System.Threading;
public class Qa110 {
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
  [DllImport("user32.dll")] public static extern IntPtr SendMessageTimeoutW(IntPtr h, uint m, IntPtr w, IntPtr l, uint flags, uint timeout, out IntPtr result);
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
      Thread.Sleep(40); waited += 40;
    }
    return IntPtr.Zero;
  }
  public static bool WaitGone(IntPtr h, int timeoutMs) {
    int waited = 0;
    while (waited <= timeoutMs) { if (!IsWindow(h)) return true; Thread.Sleep(40); waited += 40; }
    return !IsWindow(h);
  }
  public static IntPtr LP(int x, int y) { return (IntPtr)(((y & 0xFFFF) << 16) | (x & 0xFFFF)); }
  public static void Post(IntPtr h, uint m, int w, int l) { PostMessageW(h, m, (IntPtr)w, (IntPtr)l); }
  public static void PostLP(IntPtr h, uint m, int w, int x, int y) { PostMessageW(h, m, (IntPtr)w, LP(x,y)); }
  public static bool Alive(IntPtr h, int timeoutMs) {
    IntPtr r; return SendMessageTimeoutW(h, 0, IntPtr.Zero, IntPtr.Zero, 2, (uint)timeoutMs, out r) != IntPtr.Zero;
  }
  public static void PostWheel(IntPtr h, int screenX, int screenY, int delta) {
    long wp = (long)((delta & 0xFFFF) << 16);
    PostMessageW(h, 0x020A, (IntPtr)wp, LP(screenX, screenY));
  }
}
"@

$script:fails = 0
$script:proc = $null
function Check([bool]$cond, [string]$what) {
  if ($cond) { Write-Output "PASS  $what" } else { Write-Output "FAIL  $what"; $script:fails++ }
}

# ---- fixtures -------------------------------------------------------------
$script:names = @(
  "记事本", "Visual Studio Code", "文档归档", "JPG → PNG 批量转换器",
  "设计规范 v2.4（最终版）", "Git Bash", "项目周报-2026-12", "截图工具",
  "PowerShell 7", "中英文 mixed 名称示例", "素材库", "计算器"
)
function Write-Fixture([string]$name, [hashtable]$opts = @{}) {
  $dir = Join-Path $tmpRoot $name
  if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
  New-Item -ItemType Directory -Force -Path (Join-Path $dir "links"), (Join-Path $dir "icons") | Out-Null
  $themeMode = if ($opts.ContainsKey("themeMode")) { [int]$opts["themeMode"] } else { 1 }
  $style = if ($opts.ContainsKey("style")) { [int]$opts["style"] } else { 0 }
  $itemCount = if ($opts.ContainsKey("itemCount")) { [int]$opts["itemCount"] } else { 24 }
  $raw = [ordered]@{}
  $s = [ordered]@{
    hotkey = "Alt+Q"; hotkeyMods = 0; hotkeyVk = 0; hideAfterLaunch = $false; autoInstallUpdate = $false
    themeMode = $themeMode; hotkeyEnabled = $false; layoutVersion = 1; sidebarWidth = 0; style = $style; opacity = 100
    lastCategoryId = "c1"; nextCategoryId = 10; nextItemId = 1000
    window = [ordered]@{ x = 100; y = 100; w = 720; h = 480 }
  }
  if ($opts.ContainsKey("tier")) { $s["shortcutIconSize"] = [string]$opts["tier"] }
  if ($opts.ContainsKey("rawTier")) { $s["shortcutIconSize"] = $opts["rawTier"] }
  $batch = $opts.ContainsKey("batch") -and [bool]$opts["batch"]
  $tools = Join-Path $dir "tools"
  $marker = Join-Path $dir "marker.txt"
  if ($batch) {
    New-Item -ItemType Directory -Force -Path $tools | Out-Null
    $nl = [Environment]::NewLine
    $allIds = @()
    for ($n = 1; $n -le $itemCount; $n++) { $allIds += $n }
    $allIds += @(901, 902, 950)
    foreach ($n in $allIds) {
      # A space before '>' matters: cmd treats a single digit directly before
      # the redirection operator as a file handle (echo 1>file would print nothing).
      $content = '@echo off' + $nl + 'echo ' + $n + ' >"' + $marker + '"' + $nl + 'exit /b 0' + $nl
      [IO.File]::WriteAllText((Join-Path $tools ("item-" + $n + ".cmd")), $content, [Text.Encoding]::ASCII)
    }
  }
  $script:batchTools = $tools
  $items = @()
  for ($i = 1; $i -le $itemCount; $i++) {
    $label = $script:names[($i - 1) % $script:names.Count]
    if ($i -gt $script:names.Count) { $label = "$label #$i" }
    $target = if ($batch) { Join-Path $tools ("item-" + $i + ".cmd") } else { "C:\Windows\System32\notepad.exe" }
    $items += [ordered]@{ id = "i$i"; name = $label; kind = "path"; target = $target; addedAt = 1 }
  }
  $raw["version"] = 1
  $raw["settings"] = $s
  $raw["categories"] = @(
    [ordered]@{ id = "c1"; name = "快捷方式"; items = $items },
    [ordered]@{ id = "c2"; name = "设计素材"; items = @(
      [ordered]@{ id = "i901"; name = "色彩规范"; kind = "path"; target = $(if ($batch) { Join-Path $tools "item-901.cmd" } else { "C:\Windows\System32\notepad.exe" }); addedAt = 1 },
      [ordered]@{ id = "i902"; name = "图标导出模板 2026"; kind = "path"; target = $(if ($batch) { Join-Path $tools "item-902.cmd" } else { "C:\Windows\System32\notepad.exe" }); addedAt = 1 }
    ) },
    [ordered]@{ id = "c3"; name = "空分类"; items = @() },
    [ordered]@{ id = "c4"; name = "开发工具"; items = @(
      [ordered]@{ id = "i950"; name = "终端"; kind = "path"; target = $(if ($batch) { Join-Path $tools "item-950.cmd" } else { "C:\Windows\System32\notepad.exe" }); addedAt = 1 }
    ) }
  )
  $json = $raw | ConvertTo-Json -Depth 12
  [IO.File]::WriteAllText((Join-Path $dir "data.json"), $json, (New-Object Text.UTF8Encoding($false)))
  return $dir
}
function Read-Data([string]$dir) {
  return (Get-Content (Join-Path $dir "data.json") -Raw -Encoding UTF8 | ConvertFrom-Json)
}
# ---- app + capture --------------------------------------------------------
function Launch([string]$dir) {
  if ($script:proc -and -not $script:proc.HasExited) { try { $script:proc.Kill(); $script:proc.WaitForExit(2000) | Out-Null } catch {} }
  $env:GYP_DATA_DIR = $dir
  $script:proc = Start-Process -FilePath $exe -PassThru
  Remove-Item Env:GYP_DATA_DIR -ErrorAction SilentlyContinue
  $h = [Qa110]::WaitClass([uint32]$script:proc.Id, "Gyp.MainWindow", 6000)
  if ($h -eq [IntPtr]::Zero) { throw "main window did not appear" }
  Start-Sleep -Milliseconds 450
  [void][Qa110]::SetWindowPos($h, [IntPtr]::Zero, 60, 60, 720, 480, 0x0004)
  Start-Sleep -Milliseconds 450
  return $h
}
function Stop-App {
  if ($script:proc -and -not $script:proc.HasExited) { try { $script:proc.Kill(); $script:proc.WaitForExit(2000) | Out-Null } catch {} }
  $script:proc = $null
  Start-Sleep -Milliseconds 250
}
function Capture-Window([IntPtr]$h, [string]$path) {
  [void][Qa110]::SetForegroundWindow($h)
  [void][Qa110]::SetWindowPos($h, [IntPtr](-1), 0, 0, 0, 0, 0x0013)
  Start-Sleep -Milliseconds 380
  $r = New-Object Qa110+RECT; [void][Qa110]::GetWindowRect($h, [ref]$r)
  $w = $r.Right - $r.Left; $ht = $r.Bottom - $r.Top
  $bmp = New-Object System.Drawing.Bitmap($w, $ht)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($r.Left, $r.Top, 0, 0, (New-Object System.Drawing.Size($w, $ht)))
  $g.Dispose()
  $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
  [void][Qa110]::SetWindowPos($h, [IntPtr](-2), 0, 0, 0, 0, 0x0013)
  return @{ left = $r.Left; top = $r.Top; width = $w; height = $ht }
}
function Save-Shot([string]$name, [IntPtr]$h) {
  $path = Join-Path $docs $name
  $rect = Capture-Window $h $path
  Write-Output ("SHOT $name ($($rect.width) x $($rect.height))")
}
function Click-At([IntPtr]$h, [int]$x, [int]$y) {
  [Qa110]::PostLP($h, 0x0200, 0, $x, $y); Start-Sleep -Milliseconds 50
  [Qa110]::PostLP($h, 0x0201, 1, $x, $y); Start-Sleep -Milliseconds 70
  [Qa110]::PostLP($h, 0x0202, 0, $x, $y); Start-Sleep -Milliseconds 90
}
# ---- settings panel helpers ------------------------------------------------
function Open-Settings([IntPtr]$h, [uint32]$procId) {
  $cr = New-Object Qa110+RECT; [void][Qa110]::GetClientRect($h, [ref]$cr)
  $scale = $cr.Right / 720.0
  $bx = [int]($cr.Right - 69 * $scale); $by = [int](20 * $scale)
  Click-At $h $bx $by
  $menu = [Qa110]::WaitClass($procId, "Gyp.PopupMenu", 2500)
  if ($menu -eq [IntPtr]::Zero) { return [IntPtr]::Zero }
  Start-Sleep -Milliseconds 150
  $mr = New-Object Qa110+RECT; [void][Qa110]::GetClientRect($menu, [ref]$mr)
  $mx = [int]($mr.Right / 2); $my = [int](16 * ($mr.Bottom / 56.0))
  Click-At $menu $mx $my
  $panel = [Qa110]::WaitClass($procId, "Gyp.SettingsPanel", 3000)
  if ($panel -ne [IntPtr]::Zero) { Start-Sleep -Milliseconds 420 }
  return $panel
}
function Panel-Scale([IntPtr]$panel) {
  $r = New-Object Qa110+RECT; [void][Qa110]::GetClientRect($panel, [ref]$r)
  return $r.Right / 478.0
}
function Select-Tier([IntPtr]$panel, [int]$index) {
  $s = Panel-Scale $panel
  $x = [int]((132 + $index * 60 + 30) * $s); $y = [int]((188 - 1 + 14) * $s)
  Click-At $panel $x $y
}
function Press-Button([IntPtr]$panel, [string]$which) {
  $s = Panel-Scale $panel
  $x = switch ($which) { "ok" { 329 } "cancel" { 413 } default { 70 } }
  $y = 426 + 15
  Click-At $panel ([int]($x * $s)) ([int]($y * $s))
}
function Get-SelectedTier([IntPtr]$panel, [string]$probeName) {
  $probe = Join-Path $tmpRoot ("probe-" + $probeName + ".png")
  $rect = Capture-Window $panel $probe
  $bmp = [System.Drawing.Bitmap]::FromFile($probe)
  $s = $bmp.Width / 478.0
  $best = -1; $bestChroma = -1; $all = @()
  for ($i = 0; $i -lt 3; $i++) {
    $x = [int]((132 + $i * 60 + 9) * $s); $y = [int]((188 - 1 + 14) * $s)
    $c = $bmp.GetPixel($x, $y)
    $mx = [Math]::Max($c.R, [Math]::Max($c.G, $c.B)); $mn = [Math]::Min($c.R, [Math]::Min($c.G, $c.B))
    $chroma = $mx - $mn
    $all += $chroma
    if ($chroma -gt $bestChroma) { $bestChroma = $chroma; $best = $i }
  }
  $bmp.Dispose()
  return @{ index = $best; chroma = $all; rect = $rect }
}

function Measure-IconRuns([string]$path, [int]$scanY, [int]$startX = 112) {
  # Classic light background is uniform #F7F7F8. Scan one horizontal line
  # through the centre of the first grid row and report runs that differ from it.
  $bmp = [System.Drawing.Bitmap]::FromFile($path)
  $runs = @()
  $inRun = $false; $start = 0
  for ($x = $startX; $x -lt $bmp.Width - 4; $x++) {
    $c = $bmp.GetPixel($x, $scanY)
    $diff = [Math]::Max([Math]::Abs([int]$c.R - 247), [Math]::Max([Math]::Abs([int]$c.G - 247), [Math]::Abs([int]$c.B - 248)))
    $ink = $diff -ge 5
    if ($ink -and -not $inRun) { $inRun = $true; $start = $x }
    elseif (-not $ink -and $inRun) {
      $inRun = $false
      if (($x - $start) -ge 8) { $runs += [pscustomobject]@{ Left = $start; Right = $x - 1; Width = $x - $start; Centre = [Math]::Round(($start + $x - 1) / 2.0, 1) } }
    }
  }
  if ($inRun -and ($bmp.Width - 4 - $start) -ge 8) { $runs += [pscustomobject]@{ Left = $start; Right = $bmp.Width - 5; Width = $bmp.Width - 4 - $start; Centre = [Math]::Round(($start + $bmp.Width - 5) / 2.0, 1) } }
  $bmp.Dispose()
  return $runs
}

if ($Scenario -eq "all" -or $Scenario -eq "tiers") {
  Write-Output "--- grid layout: three tiers at 100% (classic light) ---"
  $expect = @(
    @{ key = "small"; tier = "small"; px = 32; cell = 80; cols = 6; scanY = 76 },
    @{ key = "standard"; tier = "standard"; px = 48; cell = 96; cols = 5; scanY = 84 },
    @{ key = "large"; tier = "large"; px = 64; cell = 112; cols = 5; scanY = 92 }
  )
  foreach ($e in $expect) {
    $dir = Write-Fixture ("tier-" + $e.key) @{ themeMode = 1; style = 0; itemCount = 24; tier = $e.tier }
    $h = Launch $dir
    Start-Sleep -Milliseconds 1600
    Save-Shot ("qa110-grid-" + $e.key + ".png") $h
    $runs = @(Measure-IconRuns (Join-Path $docs ("qa110-grid-" + $e.key + ".png")) $e.scanY)
    $summary = ($runs | ForEach-Object { "$($_.Centre):$($_.Width)" }) -join " "
    Write-Output ("  measured row (centre:width): " + $summary)
    Check ($runs.Count -eq $e.cols) ("$($e.key): first row has $($e.cols) icon boxes (measured $($runs.Count))")
    if ($runs.Count -eq $e.cols) {
      $widthsOk = $true; $pitchOk = $true
      for ($i = 0; $i -lt $runs.Count; $i++) {
        # A placeholder fills the whole box; a real icon may have transparent
        # margins in its artwork. Neither may exceed the tier's icon box.
        if ($runs[$i].Width -gt ($e.px + 2) -or $runs[$i].Width -lt [Math]::Round($e.px * 0.75)) { $widthsOk = $false }
        if ($i -gt 0 -and [Math]::Abs(($runs[$i].Centre - $runs[$i-1].Centre) - ($e.cell + 4)) -gt 2) { $pitchOk = $false }
      }
      Check $widthsOk "$($e.key): every icon fits its $($e.px) px box (measured widths within $([Math]::Round($e.px * 0.75))..$($e.px) px)"
      Check $pitchOk "$($e.key): column pitch is $($e.cell + 4) px (cell $($e.cell) + 4 px gap)"
      $labels = $runs.Count
    }
    Stop-App
  }
}

function Send-Key([IntPtr]$h, [int]$vk) {
  [Qa110]::Post($h, 0x0100, $vk, 0); Start-Sleep -Milliseconds 50
  [Qa110]::Post($h, 0x0101, $vk, 0); Start-Sleep -Milliseconds 70
}
function Read-TextFile([string]$path) { return [IO.File]::ReadAllText($path, [Text.Encoding]::UTF8) }
$script:layoutExpect = @{
  small    = @{ px = 32; cell = 80;  cols = 6; scanY = 76 }
  standard = @{ px = 48; cell = 96;  cols = 5; scanY = 84 }
  large    = @{ px = 64; cell = 112; cols = 5; scanY = 92 }
}
function Assert-GridTier([string]$key, [string]$shotName) {
  $e = $script:layoutExpect[$key]
  $runs = @(Measure-IconRuns (Join-Path $docs $shotName) $e.scanY)
  $summary = ($runs | ForEach-Object { "$($_.Centre):$($_.Width)" }) -join " "
  Write-Output ("  $key measured row: $summary")
  Check ($runs.Count -eq $e.cols) "$key grid: $($e.cols) columns in the first row (measured $($runs.Count))"
  if ($runs.Count -eq $e.cols) {
    $widthsOk = $true; $pitchOk = $true
    for ($i = 0; $i -lt $runs.Count; $i++) {
      if ($runs[$i].Width -gt ($e.px + 2) -or $runs[$i].Width -lt [Math]::Round($e.px * 0.75)) { $widthsOk = $false }
      if ($i -gt 0 -and [Math]::Abs(($runs[$i].Centre - $runs[$i-1].Centre) - ($e.cell + 4)) -gt 2) { $pitchOk = $false }
    }
    Check $widthsOk "$key grid: icons fit the $($e.px) px box"
    Check $pitchOk "$key grid: pitch is $($e.cell + 4) px (cell $($e.cell) + 4 gap)"
  }
}

if ($Scenario -eq "settings") {
  Write-Output "--- settings: keyboard, mouse, OK, cancel, restart ---"
  $dir = Write-Fixture "settings-flow" @{ themeMode = 1; style = 0; itemCount = 24 }
  $procId = 0
  $h = Launch $dir
  $procId = [uint32]$script:proc.Id
  $panel = Open-Settings $h $procId
  Check ($panel -ne [IntPtr]::Zero) "old config: settings opens"
  Save-Shot "qa110-settings-standard.png" $panel
  $sel = Get-SelectedTier $panel "flow-default"
  Write-Output ("  default chroma: " + ($sel.chroma -join ", "))
  Check ($sel.index -eq 1) "old config without field selects standard (measured index $($sel.index))"

  # 15 Tab presses enter the segmented control at the selected option.
  for ($k = 0; $k -lt 15; $k++) { Send-Key $panel 0x09 }
  Save-Shot "qa110-settings-focus-standard.png" $panel
  # Right selects large; Left twice selects small; Space confirms the focused option.
  Send-Key $panel 0x27; Start-Sleep -Milliseconds 160
  $sel = Get-SelectedTier $panel "flow-right"
  Check ($sel.index -eq 2) "keyboard Right selects the large segment in the panel"
  Save-Shot "qa110-settings-keyboard-large.png" $panel
  Send-Key $panel 0x25; Start-Sleep -Milliseconds 160
  Send-Key $panel 0x25; Start-Sleep -Milliseconds 160
  $sel = Get-SelectedTier $panel "flow-left2"
  Check ($sel.index -eq 0) "keyboard Left twice selects the small segment"
  Send-Key $panel 0x20; Start-Sleep -Milliseconds 160
  # Tab must leave the whole segmented control (one Tab stop) and land on the next
  # control in the order, 检查更新; Space there proves the focus moved out.
  Send-Key $panel 0x09
  Send-Key $panel 0x20; Start-Sleep -Milliseconds 200
  Check ([Qa110]::WaitGone($panel, 1500)) "Tab leaves the segmented control and Space activates the next focused control"
  $updatePanel = [Qa110]::WaitClass($procId, "Gyp.UpdatePanel", 3000)
  Check ($updatePanel -ne [IntPtr]::Zero) "the control reached after Tab is 检查更新 (update panel opens)"
  if ($updatePanel -ne [IntPtr]::Zero) {
    Start-Sleep -Milliseconds 300
    # The update panel is a dialog-style loop; WM_CLOSE closes it deterministically.
    [Qa110]::Post($updatePanel, 0x0010, 0, 0)
    Check ([Qa110]::WaitGone($updatePanel, 2000)) "update panel closes after checking Tab navigation"
  }
  Start-Sleep -Milliseconds 700
  Check ((Read-Data $dir).settings.shortcutIconSize -eq "small") "OK persists the keyboard-chosen tier as small"
  Check ([Qa110]::Alive($h, 500)) "main window responsive after applying small"
  Start-Sleep -Milliseconds 1300
  Save-Shot "qa110-grid-after-ok-small.png" $h
  Assert-GridTier "small" "qa110-grid-after-ok-small.png"
  Stop-App

  # Restart with the saved small tier.
  $h = Launch $dir; $procId = [uint32]$script:proc.Id
  $panel = Open-Settings $h $procId
  $sel = Get-SelectedTier $panel "restart-small"
  Check ($sel.index -eq 0) "restart keeps small selected in settings"
  # Cancel must not commit the previewed choice.
  Select-Tier $panel 2
  $sel = Get-SelectedTier $panel "cancel-large-preview"
  Check ($sel.index -eq 2) "clicking a segment updates the selected state immediately"
  $before = Read-TextFile (Join-Path $dir "data.json")
  Press-Button $panel "cancel"
  Check ([Qa110]::WaitGone($panel, 1500)) "Cancel closes the settings panel"
  Start-Sleep -Milliseconds 500
  Check ((Read-Data $dir).settings.shortcutIconSize -eq "small") "Cancel keeps the saved tier small"
  Check ((Read-TextFile (Join-Path $dir "data.json")) -eq $before) "Cancel leaves data.json byte-identical"

  # Esc also discards the unconfirmed choice.
  $panel = Open-Settings $h $procId
  $sel = Get-SelectedTier $panel "after-cancel-reopen"
  Check ($sel.index -eq 0) "reopened settings still shows small after Cancel"
  Select-Tier $panel 1
  Send-Key $panel 0x1B
  Check ([Qa110]::WaitGone($panel, 1500)) "Esc closes the settings panel"
  Start-Sleep -Milliseconds 500
  Check ((Read-Data $dir).settings.shortcutIconSize -eq "small") "Esc keeps the saved tier small"

  # Small -> Standard through the real OK path, restart, measure the grid.
  $panel = Open-Settings $h $procId
  Select-Tier $panel 1
  $sel = Get-SelectedTier $panel "choose-standard"
  Check ($sel.index -eq 1) "mouse click selects standard"
  Press-Button $panel "ok"
  Check ([Qa110]::WaitGone($panel, 1500)) "OK closes settings after choosing standard"
  Start-Sleep -Milliseconds 700
  Check ((Read-Data $dir).settings.shortcutIconSize -eq "standard") "OK persists standard"
  Stop-App
  $h = Launch $dir; $procId = [uint32]$script:proc.Id
  Start-Sleep -Milliseconds 1500
  Save-Shot "qa110-grid-after-restart-standard.png" $h
  Assert-GridTier "standard" "qa110-grid-after-restart-standard.png"
  $panel = Open-Settings $h $procId
  $sel = Get-SelectedTier $panel "restart-standard"
  Check ($sel.index -eq 1) "restart keeps standard selected in settings"

  # Standard -> Large, restart, measure the grid.
  Select-Tier $panel 2
  Press-Button $panel "ok"
  Check ([Qa110]::WaitGone($panel, 1500)) "OK closes settings after choosing large"
  Start-Sleep -Milliseconds 700
  Check ((Read-Data $dir).settings.shortcutIconSize -eq "large") "OK persists large"
  Stop-App
  $h = Launch $dir; $procId = [uint32]$script:proc.Id
  Start-Sleep -Milliseconds 2000
  Save-Shot "qa110-grid-after-restart-large.png" $h
  Assert-GridTier "large" "qa110-grid-after-restart-large.png"
  $panel = Open-Settings $h $procId
  $sel = Get-SelectedTier $panel "restart-large"
  Check ($sel.index -eq 2) "restart keeps large selected in settings"
  Send-Key $panel 0x1B; [void][Qa110]::WaitGone($panel, 1500)
  Stop-App

  # Wrong types / unknown strings fall back to standard without touching the file.
  foreach ($raw in @(2, "huge")) {
    $badDir = Write-Fixture ("bad-" + [string]$raw) @{ themeMode = 1; style = 0; itemCount = 12; rawTier = $raw }
    $before = Read-TextFile (Join-Path $badDir "data.json")
    $h = Launch $badDir; $procId = [uint32]$script:proc.Id
    $panel = Open-Settings $h $procId
    $sel = Get-SelectedTier $panel ("bad-" + [string]$raw)
    Check ($sel.index -eq 1) "invalid shortcutIconSize ($raw) falls back to standard in the UI"
    Check ((Read-Data $badDir).settings.shortcutIconSize -eq "standard") "invalid shortcutIconSize ($raw) is normalised to standard on the next save"
    Send-Key $panel 0x1B; [void][Qa110]::WaitGone($panel, 1500)
    Stop-App
  }
}

function RightClick-At([IntPtr]$h, [int]$x, [int]$y) {
  [Qa110]::PostLP($h, 0x0200, 0, $x, $y); Start-Sleep -Milliseconds 50
  [Qa110]::PostLP($h, 0x0204, 2, $x, $y); Start-Sleep -Milliseconds 100
}
function Drag-FromTo([IntPtr]$h, [int]$x1, [int]$y1, [int]$x2, [int]$y2) {
  [Qa110]::PostLP($h, 0x0200, 0, $x1, $y1); Start-Sleep -Milliseconds 40
  [Qa110]::PostLP($h, 0x0201, 1, $x1, $y1); Start-Sleep -Milliseconds 60
  for ($i = 1; $i -le 12; $i++) {
    $cx = [int]($x1 + ($x2 - $x1) * $i / 12); $cy = [int]($y1 + ($y2 - $y1) * $i / 12)
    [Qa110]::PostLP($h, 0x0200, 1, $cx, $cy); Start-Sleep -Milliseconds 22
  }
  Start-Sleep -Milliseconds 40
  [Qa110]::PostLP($h, 0x0202, 0, $x2, $y2); Start-Sleep -Milliseconds 80
}
function Clear-Marker([string]$dir) { Remove-Item (Join-Path $dir "marker.txt") -Force -ErrorAction SilentlyContinue }
function Wait-Marker([string]$dir, [string]$expected, [int]$timeoutMs = 4000) {
  $p = Join-Path $dir "marker.txt"
  $sw = [Diagnostics.Stopwatch]::StartNew()
  while ($sw.ElapsedMilliseconds -lt $timeoutMs) {
    if (Test-Path $p) {
      $t = ""
      try { $t = ([IO.File]::ReadAllText($p)).Trim() } catch { $t = "" }
      if ($t -eq $expected) { return $true }
    }
    Start-Sleep -Milliseconds 50
  }
  return $false
}
function Grid-Geometry([int]$cellPx) {
  $clientW = 720; $sidebar = 116; $title = 40; $pad = 12; $gap = 4
  $contentW = $clientW - $sidebar - 2 * $pad
  $cols = [Math]::Max(1, [Math]::Floor(($contentW + $gap) / ($cellPx + $gap)))
  $used = $cols * $cellPx + ($cols - 1) * $gap
  $originX = $sidebar + $pad + [Math]::Max(0, ($contentW - $used) / 2.0)
  return @{ cols = [int]$cols; originX = $originX; originY = $title + $pad; cell = $cellPx; pitch = $cellPx + $gap }
}
function Cell-Center($g, [int]$index) {
  $col = $index % $g.cols; $row = [Math]::Floor($index / $g.cols)
  return @{ x = [int]($g.originX + $col * $g.pitch + $g.cell / 2.0); y = [int]($g.originY + $row * $g.pitch + $g.cell / 2.0) }
}

if ($Scenario -eq "functional") {
  Write-Output "--- click, keyboard, right-click, drag and category switch per tier ---"
  foreach ($t in @(@{ key = "small"; cell = 80 }, @{ key = "standard"; cell = 96 }, @{ key = "large"; cell = 112 })) {
    $dir = Write-Fixture ("func-" + $t.key) @{ themeMode = 1; style = 0; itemCount = 36; tier = $t.key; batch = $true }
    $h = Launch $dir
    $procId = [uint32]$script:proc.Id
    $geo = Grid-Geometry $t.cell
    Start-Sleep -Milliseconds 500

    Clear-Marker $dir
    $p = Cell-Center $geo 0
    Click-At $h $p.x $p.y
    Check (Wait-Marker $dir "1") "$($t.key): clicking the first tile launches item 1"
    Check ([Qa110]::IsWindowVisible($h)) "$($t.key): window stays visible after launch (hideAfterLaunch=false)"

    $p = Cell-Center $geo 1
    RightClick-At $h $p.x $p.y
    $menu = [Qa110]::WaitClass($procId, "Gyp.PopupMenu", 2200)
    Check ($menu -ne [IntPtr]::Zero) "$($t.key): right-clicking a tile at the new geometry opens its menu"
    if ($menu -ne [IntPtr]::Zero) {
      Send-Key $menu 0x1B
      Check ([Qa110]::WaitGone($menu, 1500)) "$($t.key): Esc closes the tile menu"
    }
    Start-Sleep -Milliseconds 200

    # Keyboard: Right selects index 0, Down moves to the item one row below (index = columns),
    # Enter launches whatever is selected - the marker proves the hit target.
    Send-Key $h 0x27
    Send-Key $h 0x28
    Clear-Marker $dir
    Send-Key $h 0x0D
    $expected = [string]($geo.cols + 1)
    Check (Wait-Marker $dir $expected) "$($t.key): Right/Down select item $expected (columns=$($geo.cols)) and Enter launches it"

    Start-Sleep -Milliseconds 150
    $a = Cell-Center $geo 0; $b = Cell-Center $geo 2
    Drag-FromTo $h $a.x $a.y $b.x $b.y
    Start-Sleep -Milliseconds 1150
    $d = Read-Data $dir
    $order = @($d.categories[0].items | ForEach-Object { $_.id })
    Check ($order.Count -ge 3 -and $order[0] -eq "i2" -and $order[1] -eq "i3" -and $order[2] -eq "i1") "$($t.key): dragging the first tile to the third slot reorders to i2,i3,i1"

    Clear-Marker $dir
    Click-At $h 58 102
    Start-Sleep -Milliseconds 600
    $p = Cell-Center $geo 0
    Click-At $h $p.x $p.y
    Check (Wait-Marker $dir "901") "$($t.key): switching to 设计素材 and clicking its first tile launches item 901"
    Stop-App
  }
}

function Wheel-At([IntPtr]$h, [int]$clientX, [int]$clientY, [int]$delta, [int]$times) {
  $wr = New-Object Qa110+RECT; [void][Qa110]::GetWindowRect($h, [ref]$wr)
  for ($i = 0; $i -lt $times; $i++) {
    [Qa110]::PostWheel($h, ($wr.Left + $clientX), ($wr.Top + $clientY), $delta)
    Start-Sleep -Milliseconds 40
  }
}

if ($Scenario -eq "anchor") {
  Write-Output "--- scroll anchor and selection survive a tier change ---"
  $dir = Write-Fixture "anchor" @{ themeMode = 1; style = 0; itemCount = 36; tier = "standard"; batch = $true }
  $h = Launch $dir; $procId = [uint32]$script:proc.Id
  Start-Sleep -Milliseconds 500
  # Four wheel notches: 4 * 60 = 240 px in the 100 px pitch standard grid.
  Wheel-At $h 400 260 -120 4
  Start-Sleep -Milliseconds 1000
  Save-Shot "qa110-anchor-standard.png" $h
  Clear-Marker $dir
  # Row 2 (index 10, item 11) is clipped 40 px above the grid top; y=60 is inside it.
  Click-At $h 218 60
  Check (Wait-Marker $dir "11") "standard scrolled by 240 px: the visible top-left tile is item 11"
  # Clicking selected item 11 (index 10); four Right presses move selection to index 14 (item 15).
  for ($i = 0; $i -lt 4; $i++) { Send-Key $h 0x27 }

  $panel = Open-Settings $h $procId
  Check ($panel -ne [IntPtr]::Zero) "anchor: settings opens over the scrolled grid"
  Select-Tier $panel 2
  Press-Button $panel "ok"
  Check ([Qa110]::WaitGone($panel, 1500)) "anchor: OK closes settings after choosing large"
  Start-Sleep -Milliseconds 900
  Check ([Qa110]::Alive($h, 500)) "anchor: window responsive after standard -> large"
  Save-Shot "qa110-anchor-large.png" $h
  Clear-Marker $dir
  Send-Key $h 0x0D
  Check (Wait-Marker $dir "15") "standard -> large keeps item 15 selected (Enter launches 15)"
  Clear-Marker $dir
  # Large grid: columns 5, originX 130, row 2 top at y=12 (same 40 px clip), icon centre y=68.
  Click-At $h 186 68
  Check (Wait-Marker $dir "11") "standard -> large keeps item 11 as the top visible tile (anchored by id, not pixel scroll)"
  Start-Sleep -Milliseconds 150

  # Clicking item 11 set selection to index 10. large -> small must clamp the scroll
  # to the bottom of the shorter content and keep that selection.
  $panel = Open-Settings $h $procId
  Select-Tier $panel 0
  Press-Button $panel "ok"
  Check ([Qa110]::WaitGone($panel, 1500)) "anchor: OK closes settings after choosing small"
  Start-Sleep -Milliseconds 900
  Save-Shot "qa110-anchor-small.png" $h
  Clear-Marker $dir
  Send-Key $h 0x0D
  Check (Wait-Marker $dir "11") "large -> small keeps item 11 selected even though it moved rows"
  Clear-Marker $dir
  # Small grid max scroll is 84 px; row 1 (items 7..12) is then aligned at the grid top
  # (cell y=52..132). If scroll were left at an illegal 124 px, y=100 would hit item 13.
  Click-At $h 208 100
  Check (Wait-Marker $dir "7") "large -> small clamps scroll to the legal bottom and y=100 hits item 7, not item 13"
  Stop-App
}

if ($Scenario -eq "minimal") {
  Write-Output "--- minimum window 480x320 at 100%: all three tiers ---"
  $minExpected = @{
    small    = @{ px = 32; cell = 80;  cols = 4; scanY = 76 }
    standard = @{ px = 48; cell = 96;  cols = 3; scanY = 84 }
    large    = @{ px = 64; cell = 112; cols = 2; scanY = 92 }
  }
  foreach ($tierKey in @("small", "standard", "large")) {
    $dir = Write-Fixture ("minimal-" + $tierKey) @{ themeMode = 1; style = 0; itemCount = 24; tier = $tierKey }
    $h = Launch $dir
    [void][Qa110]::SetWindowPos($h, [IntPtr]::Zero, 60, 60, 480, 320, 0x0004)
    Start-Sleep -Milliseconds 1800
    $shot = "qa110-min-" + $tierKey + ".png"
    Save-Shot $shot $h
    $e = $minExpected[$tierKey]
    $runs = @(Measure-IconRuns (Join-Path $docs $shot) $e.scanY 112)
    $summary = ($runs | ForEach-Object { "$($_.Centre):$($_.Width)" }) -join " "
    Write-Output ("  min $tierKey row: $summary")
    Check ($runs.Count -eq $e.cols) ("min 480x320 {0}: {1} columns in the first row (measured {2})" -f $tierKey, $e.cols, $runs.Count)
    if ($runs.Count -eq $e.cols) {
      $pOk = $true
      for ($i = 1; $i -lt $runs.Count; $i++) {
        if ([Math]::Abs(($runs[$i].Centre - $runs[$i-1].Centre) - ($e.cell + 4)) -gt 2) { $pOk = $false }
      }
      Check $pOk ("min 480x320 {0}: pitch is {1} px" -f $tierKey, ($e.cell + 4))
    }
    Stop-App
  }
}

if ($Scenario -eq "stress") {
  Write-Output "--- 300 shortcuts: rapid small -> large -> standard ---"
  $dir = Write-Fixture "stress" @{ themeMode = 1; style = 0; itemCount = 300; tier = "standard" }
  $h = Launch $dir; $procId = [uint32]$script:proc.Id
  Start-Sleep -Milliseconds 800
  Wheel-At $h 400 260 -120 5
  Start-Sleep -Milliseconds 700
  $steps = @(
    @{ name = "small"; index = 0 },
    @{ name = "large"; index = 2 },
    @{ name = "standard"; index = 1 }
  )
  foreach ($step in $steps) {
    $panel = Open-Settings $h $procId
    if ($panel -eq [IntPtr]::Zero) { Check $false "stress: settings opens for $($step.name)"; break }
    Select-Tier $panel $step.index
    # Measure from the confirming click to the closed panel and a responsive
    # main window; opening the menu/settings is harness overhead and excluded.
    $sw = [Diagnostics.Stopwatch]::StartNew()
    Press-Button $panel "ok"
    $closed = [Qa110]::WaitGone($panel, 2000)
    $responded = [Qa110]::Alive($h, 500)
    $sw.Stop()
    Check ($closed -and $responded) "stress: choosing $($step.name) closes settings and the window responds"
    Write-Output ("  OK-to-responsive for " + $step.name + ": " + $sw.ElapsedMilliseconds + " ms")
    Check ($sw.ElapsedMilliseconds -lt 900) "stress: $($step.name) applied without a stall (confirm-to-responsive $($sw.ElapsedMilliseconds) ms)"
    Check ((Read-Data $dir).settings.shortcutIconSize -eq $step.name) "stress: $($step.name) saved before the next change"
    # no sleep on purpose: go straight back into settings for the next tier
  }
  Start-Sleep -Milliseconds 1100
  $final = Read-Data $dir
  Check ($final.settings.shortcutIconSize -eq "standard") "rapid small -> large -> standard: final configuration is standard"
  Check ($final.categories[0].items.Count -eq 300) "stress: all 300 items are still present"
  Save-Shot "qa110-rapid-final-standard.png" $h
  Assert-GridTier "standard" "qa110-rapid-final-standard.png"
  $panel = Open-Settings $h $procId
  Check ($panel -ne [IntPtr]::Zero) "stress: settings reopens after the rapid sequence"
  if ($panel -ne [IntPtr]::Zero) {
    $sel = Get-SelectedTier $panel "rapid-final"
    Check ($sel.index -eq 1) "rapid small -> large -> standard: the reopened settings shows standard"
    Send-Key $panel 0x1B; [void][Qa110]::WaitGone($panel, 1500)
  }
  Stop-App
  # Restart once more and confirm the persisted choice.
  $h = Launch $dir; $procId = [uint32]$script:proc.Id
  Start-Sleep -Milliseconds 1800
  Save-Shot "qa110-rapid-restart-standard.png" $h
  Assert-GridTier "standard" "qa110-rapid-restart-standard.png"
  $panel = Open-Settings $h $procId
  $sel = Get-SelectedTier $panel "rapid-restart"
  Check ($sel.index -eq 1) "rapid sequence after restart: settings still shows standard"
  Send-Key $panel 0x1B; [void][Qa110]::WaitGone($panel, 1500)
  Stop-App
}

if ($Scenario -eq "themes") {
  Write-Output "--- settings appearance in other themes ---"
  foreach ($t in @(@{ key = "classic-dark"; mode = 2; style = 0 }, @{ key = "lavender-dark"; mode = 2; style = 2 }, @{ key = "jelly-light"; mode = 1; style = 3 })) {
    $dir = Write-Fixture ("theme-" + $t.key) @{ themeMode = $t.mode; style = $t.style; itemCount = 24; tier = "standard" }
    $h = Launch $dir; $procId = [uint32]$script:proc.Id
    $panel = Open-Settings $h $procId
    for ($k = 0; $k -lt 15; $k++) { Send-Key $panel 0x09; Start-Sleep -Milliseconds 25 }
    Save-Shot ("qa110-settings-" + $t.key + ".png") $panel
    $sel = Get-SelectedTier $panel ("theme-" + $t.key)
    Write-Output ("  " + $t.key + " chroma: " + ($sel.chroma -join ", "))
    Check ($sel.index -eq 1) "$($t.key): standard is visibly selected (measured $($sel.index))"
    Send-Key $panel 0x1B; [void][Qa110]::WaitGone($panel, 1500)
    Stop-App
  }
}

if ($Scenario -eq "updateshot") {
  $dir = Write-Fixture "updateshot" @{ themeMode = 1; style = 0; itemCount = 24; tier = "standard" }
  $h = Launch $dir; $procId = [uint32]$script:proc.Id
  $panel = Open-Settings $h $procId
  Check ($panel -ne [IntPtr]::Zero) "update-shot: settings opens"
  # 15 Tabs enter the segmented control; one more Tab lands on 检查更新.
  for ($k = 0; $k -lt 16; $k++) { Send-Key $panel 0x09; Start-Sleep -Milliseconds 20 }
  Send-Key $panel 0x20
  $up = [Qa110]::WaitClass($procId, "Gyp.UpdatePanel", 3000)
  Check ($up -ne [IntPtr]::Zero) "update-shot: update panel opens from 检查更新"
  if ($up -ne [IntPtr]::Zero) {
    Start-Sleep -Milliseconds 1800
    Save-Shot "qa110-update-light.png" $up
    [Qa110]::Post($up, 0x0010, 0, 0)
    [void][Qa110]::WaitGone($up, 2000)
  }
  Stop-App
}

Write-Output ("QA done, failures: " + $script:fails)
if ($script:fails -gt 0) { exit 1 }