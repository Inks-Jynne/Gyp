# 再加一批测试分类与快捷方式（先备份，只追加）
$ErrorActionPreference = 'Stop'
$path = Join-Path $env:APPDATA 'Gyp\data.json'
if (-not (Test-Path $path)) { Write-Output '找不到 data.json'; exit 1 }
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
Copy-Item $path "$path.bak-$stamp"
Write-Output "已备份到 $path.bak-$stamp"

$data = [IO.File]::ReadAllText($path, [Text.Encoding]::UTF8) | ConvertFrom-Json
$itemId = [int]$data.settings.nextItemId
$catId = [int]$data.settings.nextCategoryId

function NewEntry([string]$name, [string]$target, [string]$args = '', [string]$workDir = '') {
  $script:itemId++
  return [pscustomobject]@{
    id = ('i' + $script:itemId); name = $name; kind = 'path'; target = $target
    addedAt = 0; workDir = $workDir; args = $args; iconPath = ''; runAsAdmin = $false
  }
}

$plan = @(
  @{ name = '办公与文档'; items = @(
      @('记事本',      'C:\Windows\System32\notepad.exe'),
      @('写字板',      'C:\Windows\System32\write.exe'),
      @('字符映射表',  'C:\Windows\System32\charmap.exe'),
      @('放大镜',      'C:\Windows\System32\magnify.exe'),
      @('屏幕键盘',    'C:\Windows\System32\osk.exe'),
      @('便笺（打开 README）', 'C:\Windows\System32\notepad.exe', 'D:\DeepSeek_Harness_DL\DP_Projects\Table_box\README.md')
  )},
  @{ name = '网络与远程'; items = @(
      @('远程桌面',    'C:\Windows\System32\mstsc.exe'),
      @('快速助手',    'C:\Windows\System32\msra.exe'),
      @('网络连通性测试', 'C:\Windows\System32\ping.exe'),
      @('命令行下载',  'C:\Windows\System32\curl.exe', '--help'),
      @('凭据管理',    'C:\Windows\System32\control.exe', '/name Microsoft.CredentialManager')
  )},
  @{ name = '系统维护'; items = @(
      @('性能监视器',  'C:\Windows\System32\perfmon.exe'),
      @('事件查看器',  'C:\Windows\System32\eventvwr.msc'),
      @('磁盘管理',    'C:\Windows\System32\diskmgmt.msc'),
      @('组策略',      'C:\Windows\System32\gpedit.msc'),
      @('注册表编辑器','C:\Windows\System32\regedit.exe'),
      @('控制台',      'C:\Windows\System32\mmc.exe')
  )},
  @{ name = '多媒体'; items = @(
      @('音量合成器',  'C:\Windows\System32\sndvol.exe'),
      @('蓝牙传输',    'C:\Windows\System32\fsquirt.exe'),
      @('讲述人',      'C:\Windows\System32\narrator.exe'),
      @('移动中心',    'C:\Windows\System32\mblctr.exe')
  )},
  @{ name = '常用路径'; items = @(
      @('桌面',        (Join-Path $env:USERPROFILE 'Desktop')),
      @('文档',        (Join-Path $env:USERPROFILE 'Documents')),
      @('下载',        (Join-Path $env:USERPROFILE 'Downloads')),
      @('临时目录',    $env:TEMP),
      @('项目目录',    'D:\DeepSeek_Harness_DL\DP_Projects\Table_box'),
      @('Gyp 数据目录',(Join-Path $env:APPDATA 'Gyp'))
  )},
  @{ name = '压力测试'; items = @(
      @('这一段名字特别长用来测试两行之后的省略号是否正常工作', 'C:\Windows\System32\notepad.exe'),
      @('A Very Long English Shortcut Name For Two Line Ellipsis Testing', 'C:\Windows\System32\calc.exe'),
      @('记事本（重复目标一）', 'C:\Windows\System32\notepad.exe'),
      @('记事本（重复目标二）', 'C:\Windows\System32\notepad.exe'),
      @('计算器',      'C:\Windows\System32\calc.exe'),
      @('任务管理器',  'C:\Windows\System32\taskmgr.exe')
  )}
)

foreach ($group in $plan) {
  $catId++
  $items = @()
  foreach ($row in $group.items) {
    $target = $row[1]
    if (-not (Test-Path -LiteralPath $target)) { Write-Output ('  跳过（目标不存在）：' + $row[0]); continue }
    $args = if ($row.Count -ge 3) { $row[2] } else { '' }
    $items += NewEntry $row[0] $target $args
  }
  if ($items.Count -eq 0) { $catId--; continue }
  $data.categories += [pscustomobject]@{ id = ('c' + $catId); name = $group.name; items = $items }
  Write-Output ('新增分类：' + $group.name + '（' + $items.Count + ' 项）')
}

$data.settings.nextItemId = $itemId + 1
$data.settings.nextCategoryId = $catId + 1
$data.settings.lastCategoryId = 'c67'
[IO.File]::WriteAllText($path, ($data | ConvertTo-Json -Depth 32), (New-Object Text.UTF8Encoding($false)))
Write-Output ('完成，共 ' + $data.categories.Count + ' 个分类')
