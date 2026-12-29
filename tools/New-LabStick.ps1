# Draws the thumbstick of the Mechanics Lab's stick guide: the well it sits in and the cap that moves.
param([string]$Out = (Join-Path $PSScriptRoot '..\assets\MechanicsLabStick'))
Add-Type -AssemblyName System.Drawing
New-Item -ItemType Directory -Force $Out | Out-Null
$S = 1024; $C = $S / 2
function New-Canvas {
    $b = New-Object Drawing.Bitmap $S, $S, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [Drawing.Graphics]::FromImage($b); $g.SmoothingMode = 'AntiAlias'; $g.PixelOffsetMode = 'HighQuality'
    $b, $g
}
function Get-Ink([int]$a, [int]$v) { [Drawing.Color]::FromArgb($a, $v, $v, [Math]::Min(255, $v + 3)) }
# A disc shaded from its middle (moved by dx, dy) to its edge. Stops run from the edge inwards.
function Add-Disc($g, [float]$r, $colors, [float[]]$stops, [float]$dx = 0, [float]$dy = 0) {
    $path = New-Object Drawing.Drawing2D.GraphicsPath
    $path.AddEllipse($C - $r, $C - $r, 2 * $r, 2 * $r)
    $brush = New-Object Drawing.Drawing2D.PathGradientBrush $path
    $blend = New-Object Drawing.Drawing2D.ColorBlend
    $blend.Colors = [Drawing.Color[]]$colors; $blend.Positions = $stops
    $brush.InterpolationColors = $blend
    $brush.CenterPoint = New-Object Drawing.PointF ($C + $dx), ($C + $dy)
    $g.FillPath($brush, $path); $brush.Dispose(); $path.Dispose()
}
# A ring lit from the top left.
function Add-LitRing($g, [float]$r, [float]$width, [int]$light, [int]$dark, [int]$alpha = 255) {
    $box = New-Object Drawing.RectangleF ($C - $r), ($C - $r), (2 * $r), (2 * $r)
    $brush = New-Object Drawing.Drawing2D.LinearGradientBrush $box, (Get-Ink $alpha $light), (Get-Ink $alpha $dark), 55
    $pen = New-Object Drawing.Pen $brush, $width
    $g.DrawEllipse($pen, $box); $pen.Dispose(); $brush.Dispose()
}
function Save-Half($b, [string]$name) {
    $n = 256
    $small = New-Object Drawing.Bitmap $n, $n, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [Drawing.Graphics]::FromImage($small)
    $g.InterpolationMode = 'HighQualityBicubic'; $g.PixelOffsetMode = 'HighQuality'; $g.CompositingMode = 'SourceCopy'
    $g.DrawImage($b, 0, 0, $n, $n); $g.Dispose()
    $small.Save((Join-Path $Out $name)); $small.Dispose(); $b.Dispose()
}

# ---- The well: a bevelled collar around a deep hole ----
$b, $g = New-Canvas
Add-Disc $g 500 @((Get-Ink 255 46), (Get-Ink 255 62), (Get-Ink 255 62)) @(0, .08, 1)
Add-LitRing $g 488 20 128 30
Add-LitRing $g 440 26 22 92
Add-Disc $g 428 @((Get-Ink 255 8), (Get-Ink 255 17), (Get-Ink 255 25), (Get-Ink 255 25)) @(0, .28, .7, 1) 24 40
$g.Dispose(); Save-Half $b 'Well.png'

# ---- The cap: grippy rubber edge, raised rim, dished middle ----
$b, $g = New-Canvas
Add-Disc $g 506 @((Get-Ink 0 0), (Get-Ink 150 0), (Get-Ink 190 0)) @(0, .10, 1) 0 0   # Its shadow on the well.
Add-Disc $g 462 @((Get-Ink 255 30), (Get-Ink 255 66), (Get-Ink 255 78), (Get-Ink 255 78)) @(0, .12, .3, 1)
for ($i = 0; $i -lt 72; $i++) {
    $a = 2 * [Math]::PI * $i / 72; $x = [Math]::Cos($a); $y = [Math]::Sin($a)
    $lit = [int](92 - 40 * ($x * .5 + $y * .85))
    $pen = New-Object Drawing.Pen (Get-Ink 255 $lit), 15
    $pen.StartCap = 'Round'; $pen.EndCap = 'Round'
    $g.DrawLine($pen, [float]($C + $x * 408), [float]($C + $y * 408), [float]($C + $x * 446), [float]($C + $y * 446)); $pen.Dispose()
}
Add-LitRing $g 356 46 168 58
Add-LitRing $g 378 8 60 24
Add-Disc $g 334 @((Get-Ink 255 40), (Get-Ink 255 58), (Get-Ink 255 84), (Get-Ink 255 96)) @(0, .2, .75, 1) 50 90
Add-LitRing $g 334 10 18 120 200
$g.Dispose(); Save-Half $b 'Cap.png'
