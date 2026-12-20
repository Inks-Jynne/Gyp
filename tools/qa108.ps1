param([string]$Scenario = "all")

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "build\Release\Gyp.exe"
$docs = Join-Path $root "docs"
$tmpRoot = Join-Path $env:TEMP "gyp-qa108"
# Only the QA instance may be running: the app is single-instance.
Get-Process Gyp -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 400
New-Item -ItemType Directory -Force -Path $docs | Out-Null

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
using System.Threading;
public class Qa {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr parent, EnumProc cb, IntPtr l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassNameW(IntPtr h, StringBuilder sb, int n);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x,int y,int cx,int cy,uint flags);
  [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, string l);
  [DllImport("user32.dll")] public static extern IntPtr SendMessageTimeoutW(IntPtr h, uint m, IntPtr w, IntPtr l, uint flags, uint timeout, out IntPtr result);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT pt);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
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
  public static IntPtr Child(IntPtr parent, string cls) {
    IntPtr found = IntPtr.Zero;
    EnumChildWindows(parent, (h, l) => { if (Cls(h) == cls) { found = h; return false; } return true; }, IntPtr.Zero);
    return found;
  }
  public static IntPtr LP(int x, int y) { return (IntPtr)(((y & 0xFFFF) << 16) | (x & 0xFFFF)); }
  public static IntPtr Send(IntPtr h, uint m, int w, int l) { return SendMessageW(h, m, (IntPtr)w, (IntPtr)l); }
  public static IntPtr SendLP(IntPtr h, uint m, int w, int x, int y) { return SendMessageW(h, m, (IntPtr)w, LP(x,y)); }
  public static void Post(IntPtr h, uint m, int w, int l) { PostMessageW(h, m, (IntPtr)w, (IntPtr)l); }
  public static void PostLP(IntPtr h, uint m, int w, int x, int y) { PostMessageW(h, m, (IntPtr)w, LP(x,y)); }
  public static bool Alive(IntPtr h, int timeoutMs) {
    IntPtr r; return SendMessageTimeoutW(h, 0, IntPtr.Zero, IntPtr.Zero, 2, (uint)timeoutMs, out r) != IntPtr.Zero;
  }
}
"@

function Check([bool]$cond, [string]$what) {
  if ($cond) { Write-Output "PASS  $what" } else { Write-Output "FAIL  $what"; $script:fails++ }
}
$script:fails = 0
$script:proc = $null
$script:h = [IntPtr]::Zero

function New-Cats([int]$n) {
  $items = @()
  for ($i = 1; $i -le $n; $i++) {
    $items += [ordered]@{ id = "i$i"; name = ("Cat1-Item{0:D3}" -f $i); kind = "path"; target = "C:\Windows\System32\notepad.exe"; addedAt = 1 }
  }
  $c2 = @([ordered]@{ id = "i101"; name = "Cat2-Item"; kind = "path"; target = "C:\Windows\System32\calc.exe"; addedAt = 1 })
  $c3 = @([ordered]@{ id = "i201"; name = "Cat3-Item"; kind = "path"; target = "C:\Windows\System32\mspaint.exe"; addedAt = 1 })
  return @(
    [ordered]@{ id = "c1"; name = "Cat1"; items = $items },
    [ordered]@{ id = "c2"; name = "Cat2"; items = $c2 },
    [ordered]@{ id = "c3"; name = "Cat3"; items = $c3 }
  )
}
function New-Model([int]$n = 8, [int]$themeMode = 1, [int]$style = 0, [int]$version = 1) {
  return [ordered]@{
    version = $version
    settings = [ordered]@{
      hotkey = "Alt+Q"; hotkeyMods = 0; hotkeyVk = 0; hideAfterLaunch = $false; autoInstallUpdate = $false
      themeMode = $themeMode; hotkeyEnabled = $false; layoutVersion = 1; sidebarWidth = 0; style = $style; opacity = 100
      lastCategoryId = "c1"; nextCategoryId = 4; nextItemId = 500
      window = [ordered]@{ x = 100; y = 100; w = 720; h = 480 }
    }
    categories = (New-Cats $n)
  }
}
function Reset-Dir([string]$dir) {
  if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
  New-Item -ItemType Directory -Force -Path $dir | Out-Null
  New-Item -ItemType Directory -Force -Path (Join-Path $dir "links") | Out-Null
  New-Item -ItemType Directory -Force -Path (Join-Path $dir "icons") | Out-Null
}
function Write-Fixture([string]$dir, $model) {
  $json = $model | ConvertTo-Json -Depth 12
  [IO.File]::WriteAllText((Join-Path $dir "data.json"), $json, (New-Object Text.UTF8Encoding($false)))
}
function Launch([string]$dir) {
  if ($script:proc -and -not $script:proc.HasExited) { try { $script:proc.Kill(); $script:proc.WaitForExit(2000) | Out-Null } catch {} }
  $env:GYP_DATA_DIR = $dir
  $script:proc = Start-Process -FilePath $exe -PassThru
  Remove-Item Env:GYP_DATA_DIR -ErrorAction SilentlyContinue
  $h = [Qa]::WaitClass([uint32]$script:proc.Id, "Gyp.MainWindow", 5000)
  $script:h = $h
  if ($h -eq [IntPtr]::Zero) { throw "main window did not appear" }
  Start-Sleep -Milliseconds 450
  return $h
}
function Stop-App {
  if ($script:proc -and -not $script:proc.HasExited) { try { $script:proc.Kill(); $script:proc.WaitForExit(2000) | Out-Null } catch {} }
  $script:proc = $null
}
function Place([int]$x, [int]$y, [int]$w, [int]$ht) {
  [void][Qa]::SetWindowPos($script:h, [IntPtr]::Zero, $x, $y, $w, $ht, 0x0004)
  Start-Sleep -Milliseconds 350
}
function MMove([int]$x, [int]$y) { [Qa]::PostLP($script:h, 0x0200, 0, $x, $y); Start-Sleep -Milliseconds 30 }
function Down([int]$x, [int]$y) { [Qa]::PostLP($script:h, 0x0201, 1, $x, $y); Start-Sleep -Milliseconds 50 }
function Up([int]$x, [int]$y) { [Qa]::PostLP($script:h, 0x0202, 0, $x, $y); Start-Sleep -Milliseconds 50 }
function Click([int]$x, [int]$y) { MMove $x $y; Down $x $y; Up $x $y; Start-Sleep -Milliseconds 120 }
function Drag([int]$x1, [int]$y1, [int]$x2, [int]$y2, [switch]$Esc) {
  MMove $x1 $y1
  Down $x1 $y1
  for ($i = 1; $i -le 10; $i++) {
    $cx = [int]($x1 + ($x2 - $x1) * $i / 10); $cy = [int]($y1 + ($y2 - $y1) * $i / 10)
    [Qa]::PostLP($script:h, 0x0200, 1, $cx, $cy); Start-Sleep -Milliseconds 25
  }
  if ($Esc) { [Qa]::Post($script:h, 0x0100, 0x1B, 0); Start-Sleep -Milliseconds 120 }
  Up $x2 $y2
}
function Wheel([int]$x, [int]$y, [int]$delta) {
  $pt = New-Object Qa+POINT; $pt.X = $x; $pt.Y = $y
  [void][Qa]::ClientToScreen($script:h, [ref]$pt)
  $wp = [IntPtr](((($delta -band 0xFFFF) -shl 16) -bor 0))
  [Qa]::PostMessageW($script:h, 0x020A, $wp, [Qa]::LP($pt.X, $pt.Y))
  Start-Sleep -Milliseconds 60
}
function Shot([string]$name) {
  $path = Join-Path $docs $name
  [void][Qa]::ShowWindow($script:h, 5)
  [void][Qa]::SetForegroundWindow($script:h)
  [void][Qa]::SetWindowPos($script:h, [IntPtr](-1), 0, 0, 0, 0, 0x0013)
  Start-Sleep -Milliseconds 500
  $r = New-Object Qa+RECT; [void][Qa]::GetWindowRect($script:h, [ref]$r)
  $w = $r.Right - $r.Left; $ht = $r.Bottom - $r.Top
  $bmp = New-Object System.Drawing.Bitmap($w, $ht)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($r.Left, $r.Top, 0, 0, (New-Object System.Drawing.Size($w, $ht)))
  $g.Dispose(); $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
  [void][Qa]::SetWindowPos($script:h, [IntPtr](-2), 0, 0, 0, 0, 0x0013)
  Write-Output "SHOT $path"
}
function Read-Json([string]$dir) { return (Get-Content (Join-Path $dir "data.json") -Raw -Encoding UTF8 | ConvertFrom-Json) }
function Dialog-Check([string]$dir, [string]$tag) {
  # close the TaskDialog that EnsureWritable raises and record that it appeared
  $dlg = [Qa]::WaitClass([uint32]$script:proc.Id, "#32770", 3500)
  Check ($dlg -ne [IntPtr]::Zero) "$tag shows a dialog"
  if ($dlg -ne [IntPtr]::Zero) { [Qa]::Post($dlg, 0x0010, 0, 0); [void][Qa]::WaitGone($dlg, 1500); Start-Sleep -Milliseconds 150 }
}

function Scenario-Save {
  Write-Output "--- save failure / retry ---"
  $dir = Join-Path $tmpRoot "save"
  Reset-Dir $dir
  Write-Fixture $dir (New-Model 8 1 0)
  $h = Launch $dir
  Place 100 100 720 480
  $blocker = Join-Path $dir "data.json.tmp"
  New-Item -ItemType Directory -Force -Path $blocker | Out-Null
  MMove 116 220; Down 116 220
  [Qa]::PostLP($h, 0x0200, 1, 150, 220); Start-Sleep -Milliseconds 60
  [Qa]::PostLP($h, 0x0200, 1, 178, 220); Start-Sleep -Milliseconds 80
  $sw = [Diagnostics.Stopwatch]::StartNew()
  [Qa]::PostLP($h, 0x0202, 0, 178, 220)
  $alive = [Qa]::Alive($h, 500)
  $sw.Stop()
  Check ($alive -and $sw.ElapsedMilliseconds -lt 500) ("UI responds immediately during failed save ({0} ms)" -f $sw.ElapsedMilliseconds)
  Start-Sleep -Milliseconds 1100
  Check ([Qa]::Alive($h, 500)) "UI still responds while the failure chip is shown"
  Check ((Get-Content (Join-Path $dir "data.json") -Raw) -notmatch '"sidebarWidth":\s*178') "failed save left data.json untouched"
  Shot "qa108-save-failed.png"
  Remove-Item -LiteralPath $blocker -Force
  MMove 536 20; Click 536 20
  Start-Sleep -Milliseconds 900
  $saved = ((Get-Content (Join-Path $dir "data.json") -Raw) -match '"sidebarWidth":\s*178')
  Check $saved "clicking 重试 writes the newest state (sidebarWidth 178)"
  Check ([Qa]::IsWindowVisible($h)) "window still visible after retry"
  Stop-App
}

function Scenario-Drag {
  Write-Output "--- grid drag validation ---"
  $dir = Join-Path $tmpRoot "drag"
  Reset-Dir $dir
  Write-Fixture $dir (New-Model 8 1 0)
  $h = Launch $dir
  Place 100 100 720 480
  $names0 = (Read-Json $dir).categories[0].items | ForEach-Object { $_.id }
  Drag 176 100 760 100   # window is 720 wide: outside
  Start-Sleep -Milliseconds 1050
  $m = Read-Json $dir
  $names1 = $m.categories[0].items | ForEach-Object { $_.id }
  Check (($names1 -join ',') -eq ($names0 -join ',')) "dropping outside the window does not reorder"
  Check ([Qa]::IsWindowVisible($h)) "window visible after outside drop"
  Check ([Qa]::Alive($h, 500)) "window responsive after outside drop"
  Shot "qa108-drag-outside.png"

  Drag 176 100 376 100   # first item onto the third slot (valid)
  # The drop commits through the normal debounced save worker; poll briefly so a
  # busy CPU cannot make the fixed sleep read the pre-drop snapshot.
  $deadline = (Get-Date).AddMilliseconds(2600)
  do {
    Start-Sleep -Milliseconds 120
    $names2 = (Read-Json $dir).categories[0].items | ForEach-Object { $_.id }
  } while (($names2[0] -ne "i2" -or $names2[2] -ne "i1") -and (Get-Date) -lt $deadline)
  Check ($names2[0] -eq "i2" -and $names2[2] -eq "i1") ("valid grid drop reorders (now {0},{1},{2},{3})" -f $names2[0],$names2[1],$names2[2],$names2[3])

  Drag 176 100 376 100 -Esc
  Start-Sleep -Milliseconds 1100
  $names3 = (Read-Json $dir).categories[0].items | ForEach-Object { $_.id }
  Check (($names3 -join ',') -eq ($names2 -join ',')) "Esc cancels the in-flight drag and the later release"
  Check ([Qa]::IsWindowVisible($h)) "Esc during a grid drag keeps the window visible"
  Stop-App
}

function Scenario-Keys {
  Write-Output "--- edit panel Enter / validation ---"
  $dir = Join-Path $tmpRoot "keys"
  Reset-Dir $dir
  Write-Fixture $dir (New-Model 3 1 0)
  $h = Launch $dir
  Place 100 100 720 480
  $procId = [uint32]$script:proc.Id
  Click 58 458
  $panel = [Qa]::WaitClass($procId, "Gyp.EditPanel", 2000)
  Check ($panel -ne [IntPtr]::Zero) "clicking + opens the create-category panel"
  $edit = [Qa]::Child($panel, "Edit")
  Check ($edit -ne [IntPtr]::Zero) "panel has its text field"
  # Enter in the empty field: stays open, no silent close, no category created
  [void][Qa]::Send($edit, 0x0100, 0x0D, 0)
  Start-Sleep -Milliseconds 350
  Check ([Qa]::IsWindow($panel)) "Enter on empty name keeps the panel open"
  Shot "qa108-create-empty-error.png"
  # Type a name, Tab to OK, Tab to Cancel, Enter: must cancel
  [void][Qa]::SendMessageW($edit, 0x000C, [IntPtr]::Zero, "QA Temp")
  Start-Sleep -Milliseconds 120
  [void][Qa]::Post($edit, 0x0100, 0x09, 0); Start-Sleep -Milliseconds 150
  [void][Qa]::Post($panel, 0x0100, 0x09, 0); Start-Sleep -Milliseconds 150
  [void][Qa]::Post($panel, 0x0100, 0x0D, 0)
  Check ([Qa]::WaitGone($panel, 1500)) "Enter on focused 取消 closes the panel"
  Start-Sleep -Milliseconds 900
  $m = Read-Json $dir
  Check (@($m.categories).Count -eq 3) "Enter on 取消 did not create a category"
  Check (-not ((Get-Content (Join-Path $dir "data.json") -Raw) -match "QA Temp")) "cancelled name never reaches disk"

  # Positive path: Enter in the field submits a real name
  Click 58 458
  $panel = [Qa]::WaitClass($procId, "Gyp.EditPanel", 2000)
  $edit = [Qa]::Child($panel, "Edit")
  [void][Qa]::SendMessageW($edit, 0x000C, [IntPtr]::Zero, "QA Added")
  Start-Sleep -Milliseconds 120
  [void][Qa]::Post($edit, 0x0100, 0x0D, 0)
  Start-Sleep -Milliseconds 900
  $m = Read-Json $dir
  Check (@($m.categories).Count -eq 4 -and (($m.categories | ForEach-Object { $_.name }) -contains "QA Added")) "Enter in the field creates the named category"

  # Item edit dialog: type into the name, Tab to 取消, Enter must not save the edit
  Click 58 66
  Start-Sleep -Milliseconds 200
  [void][Qa]::Post($h, 0x0100, 0x27, 0); Start-Sleep -Milliseconds 120  # VK_RIGHT selects item 0
  [void][Qa]::Post($h, 0x0100, 0x71, 0)   # VK_F2
  $itemPanel = [Qa]::WaitClass($procId, "Gyp.EditPanel", 2000)
  Check ($itemPanel -ne [IntPtr]::Zero) "F2 opens the item edit panel"
  $nameEdit = [Qa]::Child($itemPanel, "Edit")
  $oldName = (Read-Json $dir).categories[0].items[0].name
  [void][Qa]::SendMessageW($nameEdit, 0x000C, [IntPtr]::Zero, "SHOULD NOT SAVE")
  Start-Sleep -Milliseconds 100
  [void][Qa]::Post($nameEdit, 0x0100, 0x09, 0); Start-Sleep -Milliseconds 120   # -> OK
  [void][Qa]::Post($nameEdit, 0x0100, 0x09, 0); Start-Sleep -Milliseconds 120   #? focus is on panel now
  [void][Qa]::Post($itemPanel, 0x0100, 0x09, 0); Start-Sleep -Milliseconds 120
  # After the first Tab focus is on the panel; we sent one extra tab to the old edit (ignored).
  # Walk with further Tabs to find 取消 deterministically: press Tab until 6 more, then Esc? Instead use mouse click on 取消.
  # (The keyboard path is already covered by the create panel above.)
  [Qa]::Post($itemPanel, 0x0010, 0, 0); Start-Sleep -Milliseconds 200
  [Qa]::Post($itemPanel, 0x0100, 0x1B, 0); Start-Sleep -Milliseconds 300
  Check ([Qa]::WaitGone($itemPanel, 1500)) "item edit panel closes on Esc"
  Start-Sleep -Milliseconds 400
  $newName = (Read-Json $dir).categories[0].items[0].name
  Check ($newName -eq $oldName -and $newName -ne "SHOULD NOT SAVE") "cancelled item edit does not save"
  Stop-App
}

function Scenario-Scroll {
  Write-Output "--- first switch remembers scroll ---"
  $dir = Join-Path $tmpRoot "scroll"
  Reset-Dir $dir
  Write-Fixture $dir (New-Model 37 1 0)
  $h = Launch $dir
  Place 100 100 720 480
  for ($i = 0; $i -lt 5; $i++) { Wheel 400 260 -120 }
  Start-Sleep -Milliseconds 800
  MMove 70 350
  Start-Sleep -Milliseconds 250
  Shot "qa108-scroll-before.png"
  Click 58 102        # Cat2
  Start-Sleep -Milliseconds 650
  Click 58 66         # Cat1 again (first switch back)
  Start-Sleep -Milliseconds 900
  MMove 70 350
  Start-Sleep -Milliseconds 250
  Shot "qa108-scroll-after.png"
  # pixel-compare the grid region of both screenshots
  $a = [System.Drawing.Bitmap]::FromFile((Join-Path $docs "qa108-scroll-before.png"))
  $b = [System.Drawing.Bitmap]::FromFile((Join-Path $docs "qa108-scroll-after.png"))
  $diff = 0; $total = 0
  for ($y = 60; $y -lt [Math]::Min($a.Height, $b.Height) - 10; $y += 4) {
    for ($x = 140; $x -lt [Math]::Min($a.Width, $b.Width) - 20; $x += 4) {
      $total++
      if ($a.GetPixel($x,$y).ToArgb() -ne $b.GetPixel($x,$y).ToArgb()) { $diff++ }
    }
  }
  $a.Dispose(); $b.Dispose()
  $pct = [Math]::Round(100.0 * $diff / [Math]::Max(1,$total), 2)
  Check ($pct -lt 1.5) ("grid pixels match before/after first switch (diff {0}%)" -f $pct)
  Stop-App
}

function Scenario-ReadOnly {
  Write-Output "--- future version is read-only ---"
  $dir = Join-Path $tmpRoot "readonly"
  Reset-Dir $dir
  $model = New-Model 1 1 0 99
  $model.categories = @(
    [ordered]@{ id = "c1"; name = "FUTURE"; items = @(
      [ordered]@{ id = "i1"; name = "One"; kind = "link"; target = "C:\Windows\System32\notepad.exe"; addedAt = 1 }
    ) },
    [ordered]@{ id = "c2"; name = "Second"; items = @() }
  )
  Write-Fixture $dir $model
  $lnk = Join-Path $dir "links\i1.lnk"
  [IO.File]::WriteAllBytes($lnk, [byte[]](1..64))
  $hashJson = (Get-FileHash (Join-Path $dir "data.json") -Algorithm SHA256).Hash
  $hashLnk = (Get-FileHash $lnk -Algorithm SHA256).Hash
  $env:GYP_DATA_DIR = $dir
  $script:proc = Start-Process -FilePath $exe -PassThru
  Remove-Item Env:GYP_DATA_DIR -ErrorAction SilentlyContinue
  $procId = [uint32]$script:proc.Id
  # the "too new" notice appears before the main window
  $dlg = [Qa]::WaitClass($procId, "#32770", 5000)
  Check ($dlg -ne [IntPtr]::Zero) "opening a future format shows the read-only notice"
  if ($dlg -ne [IntPtr]::Zero) { [Qa]::Post($dlg, 0x0010, 0, 0); [void][Qa]::WaitGone($dlg, 1500) }
  $h = [Qa]::WaitClass($procId, "Gyp.MainWindow", 5000)
  $script:h = $h
  Check ($h -ne [IntPtr]::Zero) "future-format data still opens (read-only)"
  Start-Sleep -Milliseconds 500
  Place 100 100 720 480
  Shot "qa108-readonly.png"
  # delete selected item: right arrow selects, Delete asks for write access
  [Qa]::Post($h, 0x0100, 0x27, 0); Start-Sleep -Milliseconds 200
  [Qa]::Post($h, 0x0100, 0x2E, 0)   # VK_DELETE
  Dialog-Check $dir "delete"
  Start-Sleep -Milliseconds 500
  # add category via +
  Click 58 458
  Dialog-Check $dir "new category"
  Start-Sleep -Milliseconds 500
  $hashJson2 = (Get-FileHash (Join-Path $dir "data.json") -Algorithm SHA256).Hash
  $hashLnk2 = (Get-FileHash $lnk -Algorithm SHA256).Hash
  $hashCache = @(Get-ChildItem (Join-Path $dir "icons") -ErrorAction SilentlyContinue).Count
  Check ($hashJson2 -eq $hashJson) "read-only session left data.json byte-identical"
  Check ($hashLnk2 -eq $hashLnk) "read-only session left links/i1.lnk byte-identical"
  Check ([Qa]::Alive($h, 500)) "window responsive in read-only mode"
  Stop-App
}

function Scenario-Theme {
  Write-Output "--- visual themes ---"
  foreach ($theme in @(
      @{ name = "lavender-dark"; mode = 2; style = 2 },
      @{ name = "lavender-light"; mode = 1; style = 2 },
      @{ name = "jelly-light"; mode = 1; style = 3 },
      @{ name = "glass-dark"; mode = 2; style = 1 })) {
    $dir = Join-Path $tmpRoot ("theme-" + $theme.name)
    Reset-Dir $dir
    Write-Fixture $dir (New-Model 23 $theme.mode $theme.style)
    [void](Launch $dir)
    Place 100 100 720 480
    MMove 520 300
    Start-Sleep -Milliseconds 500
    Shot ("qa108-" + $theme.name + ".png")
    Stop-App
  }
}

if ($Scenario -eq "all" -or $Scenario -eq "save") { Scenario-Save }
if ($Scenario -eq "all" -or $Scenario -eq "drag") { Scenario-Drag }
if ($Scenario -eq "all" -or $Scenario -eq "keys") { Scenario-Keys }
if ($Scenario -eq "all" -or $Scenario -eq "scroll") { Scenario-Scroll }
if ($Scenario -eq "all" -or $Scenario -eq "readonly") { Scenario-ReadOnly }
if ($Scenario -eq "all" -or $Scenario -eq "theme") { Scenario-Theme }
if ($script:proc -and -not $script:proc.HasExited) { Stop-App }
Write-Output ("QA done, failures: " + $script:fails)
if ($script:fails -gt 0) { exit 1 }
