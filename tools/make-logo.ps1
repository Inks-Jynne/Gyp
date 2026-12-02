# Generates the Gyp logo assets (v2 "stack" mark):
#   design/gyp-logo.svg              vector source, 256 canvas
#   design/gyp-logo-small-light.svg  flat version for light backgrounds
#   design/gyp-logo-small-dark.svg   flat version for dark backgrounds
#   design/png/gyp-logo-<size>.png   transparent bitmaps (16 ... 512)
#   res/app.ico                      multi-size program icon
# The mark is two rounded plates: a pale one behind, a blue gradient one in
# front. Vector rendering uses headless Chrome on a transparent page.
param(
  [string]$Chrome = (Join-Path $env:ProgramFiles 'Google\Chrome\Application\chrome.exe')
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$design = Join-Path $root 'design'
$pngDir = Join-Path $design 'png'
$tmp = Join-Path $design '_tmp'
New-Item -ItemType Directory -Force -Path $design, $pngDir, $tmp | Out-Null

$backLight = '#BECCE8'
$backDark = '#4C5878'
$frontFlat = '#3B7BF6'
$frontFrom = '#5B93FF'
$frontTo = '#2C5CE0'

function Fmt([double]$v) {
  if ([math]::Abs($v - [math]::Round($v)) -lt 0.002) { return ([int][math]::Round($v)).ToString([cultureinfo]::InvariantCulture) }
  return $v.ToString('0.###', [cultureinfo]::InvariantCulture)
}

# 256 base geometry: plate 116, offset 44, radius 32 -> bbox 160, margins 48.
function New-LogoSvg {
  param(
    [int]$Size,
    [switch]$Flat,
    [string]$Back = $backLight,
    [string]$Front = $frontFlat
  )
  $k = $Size / 256.0
  $plate = 116 * $k
  $offset = 44 * $k
  $radius = 32 * $k
  $margin = ($Size - ($plate + $offset)) / 2.0
  $frontX = $margin + $offset

  $backRect = @"
  <rect x="$(Fmt $margin)" y="$(Fmt $margin)" width="$(Fmt $plate)" height="$(Fmt $plate)" rx="$(Fmt $radius)" fill="$Back"/>
"@

  if ($Flat) {
    $frontRect = @"
  <rect x="$(Fmt $frontX)" y="$(Fmt $frontX)" width="$(Fmt $plate)" height="$(Fmt $plate)" rx="$(Fmt $radius)" fill="$Front"/>
"@
    return @"
<svg xmlns="http://www.w3.org/2000/svg" width="$Size" height="$Size" viewBox="0 0 $Size $Size" shape-rendering="geometricPrecision">
$backRect$frontRect</svg>
"@
  }

  return @"
<svg xmlns="http://www.w3.org/2000/svg" width="$Size" height="$Size" viewBox="0 0 $Size $Size" shape-rendering="geometricPrecision">
  <defs>
    <linearGradient id="front" gradientUnits="userSpaceOnUse" x1="0" y1="$(Fmt $frontX)" x2="0" y2="$(Fmt ($frontX + $plate))">
      <stop offset="0" stop-color="$frontFrom"/>
      <stop offset="1" stop-color="$frontTo"/>
    </linearGradient>
  </defs>
$backRect  <rect x="$(Fmt $frontX)" y="$(Fmt $frontX)" width="$(Fmt $plate)" height="$(Fmt $plate)" rx="$(Fmt $radius)" fill="url(#front)"/>
</svg>
"@
}

function Save-SvgAndRender([string]$svg, [int]$size, [string]$pngPath) {
  $svgPath = Join-Path $tmp ("v$size.svg")
  $htmlPath = Join-Path $tmp ("v$size.html")
  [System.IO.File]::WriteAllText($svgPath, $svg, (New-Object System.Text.UTF8Encoding($false)))
  $html = "<html><body style='margin:0;padding:0;background:transparent'><img src='v$size.svg' width='$size' height='$size' style='display:block'></body></html>"
  [System.IO.File]::WriteAllText($htmlPath, $html, (New-Object System.Text.UTF8Encoding($false)))
  if (Test-Path $pngPath) { Remove-Item $pngPath -Force }
  $url = 'file:///' + $htmlPath.Replace('\', '/')
  $profile = Join-Path $tmp 'chrome-profile'
  $chromeArgs = @(
    '--headless=new', '--disable-gpu', '--hide-scrollbars', '--no-first-run',
    '--no-default-browser-check', '--disable-extensions', "--user-data-dir=$profile",
    '--force-device-scale-factor=1', '--default-background-color=00000000',
    '--virtual-time-budget=3000', "--screenshot=$pngPath", "--window-size=$size,$size", $url
  )
  $prev = $ErrorActionPreference
  $ErrorActionPreference = 'Continue'
  & $Chrome @chromeArgs 2>&1 | Out-Null
  $ErrorActionPreference = $prev
  if (-not (Test-Path $pngPath)) { throw "render failed for size $size" }
  return $pngPath
}

[System.IO.File]::WriteAllText((Join-Path $design 'gyp-logo.svg'), (New-LogoSvg -Size 256), (New-Object System.Text.UTF8Encoding($false)))
[System.IO.File]::WriteAllText((Join-Path $design 'gyp-logo-small-light.svg'), (New-LogoSvg -Size 16 -Flat -Back $backLight -Front $frontFlat), (New-Object System.Text.UTF8Encoding($false)))
[System.IO.File]::WriteAllText((Join-Path $design 'gyp-logo-small-dark.svg'), (New-LogoSvg -Size 16 -Flat -Back $backDark -Front $frontFlat), (New-Object System.Text.UTF8Encoding($false)))

foreach ($s in @(16, 20, 24, 32, 40, 48, 64, 128, 256, 512)) {
  if ($s -le 24) {
    $svg = New-LogoSvg -Size $s -Flat -Back $backLight -Front $frontFlat
  } else {
    $svg = New-LogoSvg -Size $s
  }
  Save-SvgAndRender $svg $s (Join-Path $pngDir ("gyp-logo-$s.png")) | Out-Null
  Write-Output ("rendered gyp-logo-$s.png")
}
# ---- app.ico --------------------------------------------------------------
# Small frames are 32-bit BMP entries (readable by GDI+ and older APIs); the
# 256 frame is PNG, which the Windows 10/11 shell reads natively.

function Build-IcoEntry([string]$pngPath) {
  Add-Type -AssemblyName System.Drawing
  $bmp = [System.Drawing.Bitmap]::FromFile($pngPath)
  $w = $bmp.Width
  $h = $bmp.Height
  $rect = New-Object System.Drawing.Rectangle(0, 0, $w, $h)
  $lock = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
  $stride = $lock.Stride
  $raw = New-Object byte[] ($stride * $h)
  [System.Runtime.InteropServices.Marshal]::Copy($lock.Scan0, $raw, 0, $raw.Length)
  $bmp.UnlockBits($lock)
  $bmp.Dispose()

  $ms = New-Object System.IO.MemoryStream
  $bw = New-Object System.IO.BinaryWriter($ms)
  $bw.Write([UInt32]40)
  $bw.Write([Int32]$w)
  $bw.Write([Int32]($h * 2))
  $bw.Write([UInt16]1)
  $bw.Write([UInt16]32)
  $bw.Write([UInt32]0)
  $bw.Write([UInt32]($w * $h * 4))
  $bw.Write([Int32]0)
  $bw.Write([Int32]0)
  $bw.Write([UInt32]0)
  $bw.Write([UInt32]0)
  for ($y = $h - 1; $y -ge 0; $y--) {
    $bw.Write($raw, $y * $stride, $w * 4)
  }
  $maskStride = [int]([math]::Ceiling($w / 32.0) * 4)
  $mask = New-Object byte[] ($maskStride * $h)
  $bw.Write($mask, 0, $mask.Length)
  $bw.Flush()
  $bytes = $ms.ToArray()
  $bw.Dispose()
  $ms.Dispose()
  return , $bytes
}

function Build-Ico {
  $bmpSizes = @(16, 20, 24, 32, 40, 48, 64, 128)
  $pngSizes = @(256)
  $entries = @()
  foreach ($s in $bmpSizes) {
    $data = [byte[]](Build-IcoEntry (Join-Path $pngDir ("gyp-logo-$s.png")))
    $entries += , @{ size = $s; data = $data }
  }
  foreach ($s in $pngSizes) {
    $entries += , @{ size = $s; data = [System.IO.File]::ReadAllBytes((Join-Path $pngDir ("gyp-logo-$s.png"))) }
  }

  $out = New-Object System.IO.MemoryStream
  $bw = New-Object System.IO.BinaryWriter($out)
  $bw.Write([UInt16]0)
  $bw.Write([UInt16]1)
  $bw.Write([UInt16]$entries.Count)
  $offset = 6 + 16 * $entries.Count
  foreach ($e in $entries) {
    $dim = if ($e.size -ge 256) { 0 } else { $e.size }
    $bw.Write([Byte]$dim)
    $bw.Write([Byte]$dim)
    $bw.Write([Byte]0)
    $bw.Write([Byte]0)
    $bw.Write([UInt16]1)
    $bw.Write([UInt16]32)
    $bw.Write([UInt32]$e.data.Length)
    $bw.Write([UInt32]$offset)
    $offset += $e.data.Length
  }
  foreach ($e in $entries) { $bw.Write($e.data) }
  $bw.Flush()
  $bytes = $out.ToArray()
  $bw.Dispose()
  $out.Dispose()

  $icoPath = Join-Path $root 'res\app.ico'
  [System.IO.File]::WriteAllBytes($icoPath, $bytes)
  Write-Output ("wrote res/app.ico (" + $bytes.Length + " bytes, " + $entries.Count + " sizes)")
  Copy-Item $icoPath (Join-Path $design 'app.ico') -Force
}

Build-Ico
