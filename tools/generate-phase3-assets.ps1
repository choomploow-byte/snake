$ErrorActionPreference = "Stop"

$repo = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$output = Join-Path $repo "examples\assets"
New-Item -ItemType Directory -Force -Path $output | Out-Null

Add-Type -AssemblyName System.Drawing
$sheet = New-Object System.Drawing.Bitmap 128, 64, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
try {
    $graphics = [System.Drawing.Graphics]::FromImage($sheet)
    try {
        $graphics.Clear([System.Drawing.Color]::Transparent)
        $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
        $green = [System.Drawing.Color]::FromArgb(255, 30, 180, 105)
        $pen = New-Object System.Drawing.Pen $green, 8
        $pen.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
        $pen.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
        $brush = New-Object System.Drawing.SolidBrush $green
        try {
            $first = New-Object System.Drawing.Drawing2D.GraphicsPath
            $first.AddBezier(12, 48, 20, 8, 49, 12, 52, 28)
            $first.AddBezier(52, 28, 54, 46, 29, 54, 17, 39)
            $graphics.DrawPath($pen, $first)
            $graphics.FillEllipse($brush, 45, 20, 13, 13)
            $first.Dispose()

            $second = New-Object System.Drawing.Drawing2D.GraphicsPath
            $second.AddBezier(76, 45, 86, 10, 112, 11, 117, 28)
            $second.AddBezier(117, 28, 112, 51, 91, 53, 80, 38)
            $graphics.DrawPath($pen, $second)
            $graphics.FillEllipse($brush, 110, 20, 13, 13)
            $second.Dispose()
        } finally {
            $pen.Dispose()
            $brush.Dispose()
        }
    } finally {
        $graphics.Dispose()
    }
    $sheet.Save((Join-Path $output "snake-sprite-sheet.png"), [System.Drawing.Imaging.ImageFormat]::Png)
} finally {
    $sheet.Dispose()
}

$sampleRate = 22050
$duration = 0.18
$sampleCount = [int]($sampleRate * $duration)
$wavePath = Join-Path $output "chime.wav"
$stream = [System.IO.File]::Open($wavePath, [System.IO.FileMode]::Create)
$writer = New-Object System.IO.BinaryWriter $stream
try {
    $dataSize = $sampleCount * 2
    $writer.Write([Text.Encoding]::ASCII.GetBytes("RIFF"))
    $writer.Write([int](36 + $dataSize))
    $writer.Write([Text.Encoding]::ASCII.GetBytes("WAVEfmt "))
    $writer.Write([int]16)
    $writer.Write([int16]1)
    $writer.Write([int16]1)
    $writer.Write([int]$sampleRate)
    $writer.Write([int]($sampleRate * 2))
    $writer.Write([int16]2)
    $writer.Write([int16]16)
    $writer.Write([Text.Encoding]::ASCII.GetBytes("data"))
    $writer.Write([int]$dataSize)
    for ($index = 0; $index -lt $sampleCount; $index++) {
        $envelope = 1.0 - ($index / $sampleCount)
        $sample = [int16](12000 * $envelope * [Math]::Sin(2.0 * [Math]::PI * 660.0 * $index / $sampleRate))
        $writer.Write($sample)
    }
} finally {
    $writer.Dispose()
    $stream.Dispose()
}

Write-Host "Generated Phase 3 sprite and audio assets in $output"
