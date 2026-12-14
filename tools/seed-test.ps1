# 生成测试数据：新增若干分类与快捷方式（会先备份 data.json）
# 用法：powershell -ExecutionPolicy Bypass -File tools\seed-test.ps1
$ErrorActionPreference = 'Stop'
$path = Join-Path $env:APPDATA 'Gyp\data.json'
if (-not (Test-Path $path)) { Write-Output "找不到 $path，请先运行一次 Gyp"; exit 1 }

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$backup = "$path.bak-$stamp"
Copy-Item $path $backup
Write-Output "已备份到 $backup"

$json = [IO.File]::ReadAllText($path, [Text.Encoding]::UTF8)
$data = $json | ConvertFrom-Json

$itemId = [int]$data.settings.nextItemId
$catId = [int]$data.settings.nextCategoryId

function New-Item2([string]$name, [string]$target, [string]$args = '', [string]$workDir = '') {
  $script:itemId++
  return [pscustomobject]@{
    id       = ('i' + $script:itemId)
    name     = $name
    kind     = 'path'
    target   = $target
    addedAt  = 0
    workDir  = $workDir
    args     = $args
    iconPath = ''
    runAsAdmin = $false
  }
}

$plan = @(
  @{ name = '常用工具'; items = @(
      @('记事本', 'C:\Windows\System32\notepad.exe'),
      @('计算器', 'C:\Windows\System32\calc.exe'),
      @('字符映射表', 'C:\Windows\System32\charmap.exe'),
      @('命令提示符', 'C:\Windows\System32\cmd.exe'),
      @('控制面板', 'C:\Windows\System32\control.exe'),
      @('资源管理器', 'C:\Windows\explorer.exe')
  )},
  @{ name = '系统管理'; items = @(
      @('任务管理器', 'C:\Windows\System32\taskmgr.exe'),
      @('服务', 'C:\Windows\System32\services.msc'),
      @('设备管理器', 'C:\Windows\System32\devmgmt.msc'),
      @('计算机管理', 'C:\Windows\System32\compmgmt.msc'),
      @('系统信息', 'C:\Windows\System32\msinfo32.exe'),
      @('DirectX 诊断', 'C:\Windows\System32\dxdiag.exe')
  )},
  @{ name = '文件夹'; items = @(
      @('Windows 目录', 'C:\Windows'),
      @('用户目录', $env:USERPROFILE),
      @('桌面', (Join-Path $env:USERPROFILE 'Desktop')),
      @('Gyp 数据目录', (Join-Path $env:APPDATA 'Gyp')),
      @('项目目录', 'D:\DeepSeek_Harness_DL\DP_Projects\Table_box')
  )},
  @{ name = '开发与终端'; items = @(
      @('PowerShell', 'C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe'),
      @('PowerShell 无窗口', 'C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe', '-NoLogo -NoExit'),
      @('在项目里开终端', 'C:\Windows\System32\cmd.exe', '/k cd /d D:\DeepSeek_Harness_DL\DP_Projects\Table_box'),
      @('记事本打开说明', 'C:\Windows\System32\notepad.exe', 'D:\DeepSeek_Harness_DL\DP_Projects\Table_box\README.md')
  )},
  @{ name = '长名称与特殊'; items = @(
      @('这是一个非常长的快捷方式名称用来测试两行省略显示的效果', 'C:\Windows\System32\magnify.exe'),
      @('放大镜 Magnifier Tool With A Long English Name Too', 'C:\Windows\System32\magnify.exe'),
      @('屏幕键盘', 'C:\Windows\System32\osk.exe'),
      @('资源监视器', 'C:\Windows\System32\resmon.exe')
  )}
)

foreach ($group in $plan) {
  $catId++
  $items = @()
  foreach ($row in $group.items) {
    $args = if ($row.Count -ge 3) { $row[2] } else { '' }
    $items += New-Item2 $row[0] $row[1] $args
  }
  $data.categories += [pscustomobject]@{
    id    = ('c' + $catId)
    name  = $group.name
    items = $items
  }
  Write-Output ("新增分类：" + $group.name + "（" + $items.Count + " 项）")
}

$data.settings.nextItemId = $itemId + 1
$data.settings.nextCategoryId = $catId + 1
$data.settings.lastCategoryId = $data.categories[2].id
$data.settings.opacity = 100

[IO.File]::WriteAllText($path, ($data | ConvertTo-Json -Depth 32), (New-Object Text.UTF8Encoding($false)))
Write-Output ("完成，共 " + $data.categories.Count + " 个分类。恢复旧数据：Copy-Item '" + $backup + "' '" + $path + "' -Force")
