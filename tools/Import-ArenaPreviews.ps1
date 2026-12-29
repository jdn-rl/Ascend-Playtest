param(
    [Parameter(Mandatory)][string]$UModelExecutable,
    [Parameter(Mandatory)][string]$CookedPackages,
    [string]$BakkesModData = (Join-Path $env:APPDATA 'bakkesmod/bakkesmod/data')
)

$ErrorActionPreference = 'Stop'
$viewer = (Resolve-Path -LiteralPath $UModelExecutable).Path
$packages = (Resolve-Path -LiteralPath $CookedPackages).Path
$data = (Resolve-Path -LiteralPath $BakkesModData).Path
$destination = Join-Path $data 'AscendArenaPreviews'
$work = Join-Path ([IO.Path]::GetTempPath()) ('ascend-arena-previews-' + [Guid]::NewGuid().ToString('N'))
[IO.Directory]::CreateDirectory($work) | Out-Null
[IO.Directory]::CreateDirectory($destination) | Out-Null

$arenaPackages = @(Get-ChildItem -LiteralPath $packages -File -Filter '*_MapImage_SF.upk')
if (!$arenaPackages.Count) { throw 'Choose the CookedPCConsole folder from a Rocket League installation.' }
$imported = 0
$failures = @()
foreach ($package in $arenaPackages) {
    $arena = $package.BaseName -replace '_MapImage_SF$', ''
    if ($arena -notmatch '^[a-zA-Z0-9_]+$') { continue }
    $output = Join-Path $work ($package.BaseName + '/Texture2D/MapImage.png')
    $processArgs = @{
        FilePath = $viewer
        ArgumentList = @(
            ('-path="{0}"' -f $packages), ('-out="{0}"' -f $work),
            '-game=rocketleague', '-export', '-png', $package.Name
        )
        WindowStyle = 'Hidden'
        Wait = $true
        PassThru = $true
        WorkingDirectory = $work
        RedirectStandardOutput = Join-Path $work 'export.log'
        RedirectStandardError = Join-Path $work 'export.err'
    }
    $process = Start-Process @processArgs
    if ($process.ExitCode -ne 0 -or !(Test-Path -LiteralPath $output -PathType Leaf)) {
        $failures += $package.Name
        continue
    }
    [IO.File]::Copy($output, (Join-Path $destination ($arena + '.png')), $true)
    Remove-Item -LiteralPath $output
    $imported++
}

Write-Output "Imported $imported native previews to $destination."
foreach ($failed in $failures) { Write-Warning "Could not export $failed" }
