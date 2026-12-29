# Splits the Controls artwork into its controller and its keyboard, for the Mechanics Lab's prompt toggle.
$assets = Join-Path $PSScriptRoot '..\assets'
Add-Type -AssemblyName System.Drawing
$art = [Drawing.Image]::FromFile((Resolve-Path (Join-Path $assets 'BetterTrainingKeyboard.png')))
function New-Icon([int]$w, [int]$h) {
    $b = New-Object Drawing.Bitmap $w, $h, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [Drawing.Graphics]::FromImage($b); $g.SmoothingMode = 'AntiAlias'; $g.InterpolationMode = 'HighQualityBicubic'; $g.PixelOffsetMode = 'HighQuality'
    $b, $g
}
# The controller fills the bottom left corner of the artwork.
$b, $g = New-Icon 216 216
$g.DrawImage($art, (New-Object Drawing.Rectangle 4, 32, 208, 152), (New-Object Drawing.Rectangle 4, 123, 119, 87), 'Pixel')
# What is left of the keyboard beside it.
$g.CompositingMode = 'SourceCopy'
$g.FillRectangle([Drawing.Brushes]::Transparent, 186, 0, 30, 42); $g.FillRectangle([Drawing.Brushes]::Transparent, 204, 0, 12, 78)
$g.Dispose(); $b.Save((Join-Path $assets 'AscendController.png')); $b.Dispose()
# The keyboard, with the part behind the controller drawn in.
$b, $g = New-Icon 216 216
$g.TranslateTransform(-7, 22)
$g.SetClip((New-Object Drawing.Region (New-Object Drawing.Rectangle 0, 0, 216, 119)), 'Replace')
$g.DrawImage($art, 0, 0, 216, 216)
$g.ResetClip()
$pen = New-Object Drawing.Pen ([Drawing.Color]::White), 6; $pen.LineJoin = 'Round'
$g.DrawLines($pen, [Drawing.Point[]]@((New-Object Drawing.Point 24, 118), (New-Object Drawing.Point 24, 155), (New-Object Drawing.Point 204, 155), (New-Object Drawing.Point 204, 118)))
$g.DrawRectangle($pen, 43, 123, 18, 18); $g.DrawRectangle($pen, 74, 123, 80, 18); $g.DrawRectangle($pen, 167, 123, 18, 18)
$g.Dispose(); $b.Save((Join-Path $assets 'AscendKeyboard.png')); $b.Dispose(); $art.Dispose()
