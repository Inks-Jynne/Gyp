# Builds the in-window brand mark frames and installs the layered-glass app icon.
#
# Input artwork (design/layered-glass, supplied by the icon designer):
#   Gyp-Layered-Glass.ico  10 frames: 16,20,24,32,40,48,64,96,128 (32-bit BMP) and 256 (PNG)
#   Gyp-Layered-Glass.png  1024 px transparent master (reference only, not compiled in)
#
# Outputs:
#   res/app.ico and design/app.ico   byte-identical copy of the source ICO, linked into
#                                    Gyp.exe as IDI_APP_ICON (exe, taskbar, tray, Alt+Tab)
#   res/brand/mark-<px>.png          one PNG per ICO frame, embedded as RCDATA and drawn
#                                    by ui::BrandMark in the title bar, About box and
#                                    update panel. The small frames carry the redrawn
#                                    small-size artwork, so the 18 px title mark stays
#                                    legible instead of being a blurred downscale.
#
# Usage: powershell -ExecutionPolicy Bypass -File tools/make-logo.ps1

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$root = Split-Path -Parent $PSScriptRoot
$sourceDir = Join-Path $root 'design\layered-glass'
$sourceIco = Join-Path $sourceDir 'Gyp-Layered-Glass.ico'
$brandDir = Join-Path $root 'res\brand'
$resIco = Join-Path $root 'res\app.ico'
$designIco = Join-Path $root 'design\app.ico'
$expected = @(16, 20, 24, 32, 40, 48, 64, 96, 128, 256)

if (-not (Test-Path -LiteralPath $sourceIco)) {
    throw "Missing source icon: $sourceIco"
}
$bytes = [System.IO.File]::ReadAllBytes($sourceIco)
if ($bytes.Length -lt 6 -or $bytes[0] -ne 0 -or $bytes[1] -ne 0 -or $bytes[2] -ne 1 -or $bytes[3] -ne 0) {
    throw 'Source icon is not an ICO file.'
}
$count = [BitConverter]::ToUInt16($bytes, 4)
$entries = @()
for ($i = 0; $i -lt $count; $i++) {
    $o = 6 + 16 * $i
    $w = [int]$bytes[$o]; if ($w -eq 0) { $w = 256 }
    $h = [int]$bytes[$o + 1]; if ($h -eq 0) { $h = 256 }
    $size = [BitConverter]::ToUInt32($bytes, $o + 8)
    $offset = [BitConverter]::ToUInt32($bytes, $o + 12)
    if ($w -ne $h) { throw "Frame ${w}x${h} is not square." }
    if ($offset + $size -gt $bytes.Length) { throw "Frame $w points outside the file." }
    $isPng = ($bytes[$offset] -eq 0x89 -and $bytes[$offset + 1] -eq 0x50 -and $bytes[$offset + 2] -eq 0x4E -and $bytes[$offset + 3] -eq 0x47)
    $entries += [pscustomobject]@{ Size = $w; Offset = $offset; Length = $size; EmbeddedPng = $isPng }
}
$sizes = @($entries | ForEach-Object { $_.Size } | Sort-Object)
if (($sizes -join ',') -ne ($expected -join ',')) {
    throw "Unexpected frame set: $($sizes -join ','). Expected $($expected -join ',')."
}

New-Item -ItemType Directory -Force -Path $brandDir | Out-Null
Get-ChildItem -LiteralPath $brandDir -Filter 'mark-*.png' -File | Remove-Item -Force

foreach ($entry in $entries) {
    $outPng = Join-Path $brandDir ('mark-' + $entry.Size + '.png')
    if ($entry.EmbeddedPng) {
        # The 256 px frame is stored PNG-compressed inside the ICO: copy the bytes
        # verbatim (GDI+ cannot decode this entry at full size).
        $frame = New-Object byte[] $entry.Length
        [Array]::Copy($bytes, $entry.Offset, $frame, 0, $entry.Length)
        [System.IO.File]::WriteAllBytes($outPng, $frame)
    } else {
        $icon = New-Object System.Drawing.Icon($sourceIco, $entry.Size, $entry.Size)
        try {
            $bitmap = $icon.ToBitmap()
            if ($bitmap.Width -ne $entry.Size -or $bitmap.Height -ne $entry.Size) {
                throw "Frame $($entry.Size) decoded as $($bitmap.Width)x$($bitmap.Height)."
            }
            $bitmap.Save($outPng, [System.Drawing.Imaging.ImageFormat]::Png)
            $bitmap.Dispose()
        } finally {
            $icon.Dispose()
        }
    }
    Write-Output ('wrote ' + $outPng.Substring($root.Length + 1))
}

# The application icon is the supplied artwork itself; keep the two copies in sync.
Copy-Item -LiteralPath $sourceIco -Destination $resIco -Force
Copy-Item -LiteralPath $sourceIco -Destination $designIco -Force
Write-Output ('installed res/app.ico and design/app.ico (' + $bytes.Length + ' bytes, ' + $count + ' frames)')
