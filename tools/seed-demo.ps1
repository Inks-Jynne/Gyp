# Seeds %APPDATA%\Gyp with demo data so the grid can be inspected
# without dragging files by hand. Safe to re-run; it overwrites data.json.
param([switch]$KeepExisting)
$ErrorActionPreference = 'Stop'
$dataDir = Join-Path $env:APPDATA 'Gyp'
$linksDir = Join-Path $dataDir 'links'
$iconsDir = Join-Path $dataDir 'icons'
New-Item -ItemType Directory -Force -Path $linksDir, $iconsDir | Out-Null

$shell = New-Object -ComObject WScript.Shell
$startMenu = "$env:ProgramData\Microsoft\Windows\Start Menu\Programs"
$sources = @(
  @{ lnk = 'Google Chrome.lnk'; label = 'Chrome' },
  @{ lnk = 'Microsoft Edge.lnk'; label = 'Edge' },
  @{ lnk = 'Excel.lnk'; label = 'Excel' },
  @{ lnk = 'PowerPoint.lnk'; label = 'PowerPoint' },
  @{ lnk = 'OneNote.lnk'; label = 'OneNote' },
  @{ lnk = 'Access.lnk'; label = 'Access' },
  @{ lnk = 'Sticky Notes (new).lnk'; label = '便笺' },
  @{ lnk = 'Outlook (classic).lnk'; label = 'Outlook' }
)

$items = @()
$index = 1
foreach ($s in $sources) {
  $src = Join-Path $startMenu $s.lnk
  if (-not (Test-Path $src)) { continue }
  $id = "i$index"
  Copy-Item $src (Join-Path $linksDir "$id.lnk") -Force
  $target = ''
  try { $target = $shell.CreateShortcut($src).TargetPath } catch {}
  $items += [ordered]@{
    id = $id; name = $s.label; kind = 'link'; target = $target; addedAt = 1795996800 + $index
  }
  $index++
}

$paths = @(
  @{ path = 'C:\Windows\System32\notepad.exe'; label = '记事本' },
  @{ path = 'C:\Windows\System32\calc.exe'; label = '计算器' },
  @{ path = 'C:\Windows\explorer.exe'; label = '资源管理器' },
  @{ path = (Join-Path $env:USERPROFILE 'Desktop'); label = '桌面文件夹' },
  @{ path = 'C:\Windows\System32\mspaint.exe'; label = '画图' },
  @{ path = 'C:\Windows\System32\cmd.exe'; label = '命令行' },
  @{ path = 'C:\Windows\System32\control.exe'; label = '控制面板' }
)
foreach ($p in $paths) {
  if (-not (Test-Path $p.path)) { continue }
  $items += [ordered]@{
    id = "i$index"; name = $p.label; kind = 'path'; target = $p.path; addedAt = 1795996800 + $index
  }
  $index++
}

# One deliberately broken entry (target renamed away) to check the 40% state.
$items += [ordered]@{
  id = "i$index"; name = '已失效的应用'; kind = 'path';
  target = 'C:\Program Files\NoSuchVendor\no-such-app.exe'; addedAt = 1795996999
}
$index++

$dev = @()
$dev += [ordered]@{ id = "i$index"; name = 'Visual Studio Code'; kind = 'path'; target = 'C:\Windows\System32\notepad.exe'; addedAt = 1795997000 }
$index++
$dev += [ordered]@{ id = "i$index"; name = 'Windows PowerShell'; kind = 'path'; target = 'C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe'; addedAt = 1795997001 }
$index++
$dev += [ordered]@{ id = "i$index"; name = 'CMD'; kind = 'path'; target = 'C:\Windows\System32\cmd.exe'; addedAt = 1795997002 }
$index++

$design = @()
$design += [ordered]@{ id = "i$index"; name = '画图'; kind = 'path'; target = 'C:\Windows\System32\mspaint.exe'; addedAt = 1795997100 }
$index++

$doc = @()

$data = [ordered]@{
  version = 1
  settings = [ordered]@{
    hotkey = 'Alt+Q'
    hideAfterLaunch = $true
    window = [ordered]@{ x = 200; y = 120; w = 720; h = 480 }
    lastCategoryId = 'c1'
    nextCategoryId = 5
    nextItemId = ($index)
  }
  categories = @(
    [ordered]@{ id = 'c1'; name = '常用'; items = $items },
    [ordered]@{ id = 'c2'; name = '开发'; items = $dev },
    [ordered]@{ id = 'c3'; name = '设计'; items = $design },
    [ordered]@{ id = 'c4'; name = '办公'; items = $doc }
  )
}

$json = $data | ConvertTo-Json -Depth 8
[System.IO.File]::WriteAllText((Join-Path $dataDir 'data.json'), $json, (New-Object System.Text.UTF8Encoding($false)))
Write-Output ("seeded " + ($items.Count + $dev.Count + $design.Count) + " items -> " + $dataDir)
