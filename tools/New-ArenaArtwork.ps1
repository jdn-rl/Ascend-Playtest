<#
.SYNOPSIS
Stages the Freeplay map pictures for the release package.

.DESCRIPTION
Import-ArenaPreviews.ps1 exports the 2048x1024 map images from the player's own Rocket League install into
BakkesMod's data\AscendArenaPreviews. Those files are too large to ship (about 2.4 MB each), and the picker
shows them at 384 px. This script shrinks each one to 512x256 and writes the folder that Package-Release.ps1
bundles as assets\AscendArenaArtwork, together with the redistribution.csv manifest that Install-Ascend.ps1
verifies. Package-Release.ps1 picks the output up on its own when it exists.

The pictures are Psyonix map art. The manifest says so and says the redistribution grant is not verified;
replace the License column if a written grant is ever obtained.
#>
param(
    [string]$Source = (Join-Path $env:APPDATA 'bakkesmod/bakkesmod/data/AscendArenaPreviews'),
    [string]$Destination = (Join-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) 'build\arena-artwork'),
    [int]$Width = 512
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$inputs = @(Get-ChildItem -LiteralPath $Source -File -Filter '*.png' | Where-Object { $_.Name -match '^[a-zA-Z0-9_]+\.png$' })
if (!$inputs.Count) { throw "No arena previews found in $Source. Run tools\Import-ArenaPreviews.ps1 first." }
[IO.Directory]::CreateDirectory($Destination) | Out-Null
Get-ChildItem -LiteralPath $Destination -File | Remove-Item -Force

$rows = foreach ($file in $inputs) {
    $image = [Drawing.Image]::FromFile($file.FullName)
    try {
        $height = [int][Math]::Round($image.Height * $Width / $image.Width)
        $bitmap = New-Object Drawing.Bitmap $Width, $height, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
        try {
            $graphics = [Drawing.Graphics]::FromImage($bitmap)
            try {
                $graphics.InterpolationMode = [Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
                $graphics.PixelOffsetMode = [Drawing.Drawing2D.PixelOffsetMode]::HighQuality
                $graphics.DrawImage($image, 0, 0, $Width, $height)
            } finally { $graphics.Dispose() }
            $bitmap.Save((Join-Path $Destination $file.Name), [Drawing.Imaging.ImageFormat]::Png)
        } finally { $bitmap.Dispose() }
    } finally { $image.Dispose() }
    [pscustomobject]@{
        File = $file.Name
        SHA256 = (Get-FileHash -LiteralPath (Join-Path $Destination $file.Name) -Algorithm SHA256).Hash
        Source = 'Rocket League map image (Psyonix), exported from the project owner''s install by tools\Import-ArenaPreviews.ps1'
        License = 'Not verified: bundled at the project owner''s direction; no written redistribution grant on file'
    }
}
$rows | Export-Csv -LiteralPath (Join-Path $Destination 'redistribution.csv') -NoTypeInformation -Encoding UTF8

$bytes = ($inputs | ForEach-Object { (Get-Item -LiteralPath (Join-Path $Destination $_.Name)).Length } | Measure-Object -Sum).Sum
Write-Output ('Staged {0} map pictures ({1:N1} MB) in {2}.' -f $inputs.Count, ($bytes / 1MB), $Destination)
