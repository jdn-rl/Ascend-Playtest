param(
    [string]$DllPath = (Join-Path (Split-Path $PSScriptRoot -Parent) 'build\sharable\AscendTraining.dll'),
    [string]$HubPath,
    [string]$OutputZip,
    [string]$OutputExe,
    # Optional CSV with File, SHA256, Source and License for rights-cleared artwork
    # stored beside the CSV. Source and License must identify the actual grant.
    [string]$ArenaArtworkManifest
)

$ErrorActionPreference = 'Stop'

function Copy-ReleaseArenaArtwork([string]$Manifest, [string]$AssetsDirectory) {
    if (-not $Manifest) { return }
    $manifestFile = Get-Item -LiteralPath $Manifest
    $entries = @(Import-Csv -LiteralPath $manifestFile.FullName)
    if (!$entries.Count) { throw "Arena artwork manifest is empty: $Manifest" }
    $names = @{}
    foreach ($entry in $entries) {
        if ($entry.File -notmatch '^[a-zA-Z0-9_]+\.png$' -or $entry.SHA256 -notmatch '^[a-fA-F0-9]{64}$' -or
            [string]::IsNullOrWhiteSpace($entry.Source) -or [string]::IsNullOrWhiteSpace($entry.License) -or
            $names.ContainsKey($entry.File)) {
            throw "Invalid or duplicate arena artwork entry in ${Manifest}: $($entry.File)"
        }
        $names[$entry.File] = $true
    }
    $destination = Join-Path $AssetsDirectory 'AscendArenaArtwork'
    [IO.Directory]::CreateDirectory($destination) | Out-Null
    foreach ($entry in $entries) {
        $source = Join-Path $manifestFile.DirectoryName $entry.File
        $staged = Join-Path $destination $entry.File
        Copy-Item -LiteralPath $source -Destination $staged
        if ((Get-FileHash -LiteralPath $staged -Algorithm SHA256).Hash -ne $entry.SHA256) {
            throw "Arena artwork does not match its manifest hash: $($entry.File)"
        }
    }
    Copy-Item -LiteralPath $manifestFile.FullName -Destination (Join-Path $destination 'redistribution.csv')
}

# Freeplay map pictures ship by default: tools\New-ArenaArtwork.ps1 stages them (resized, with their manifest).
if (-not $ArenaArtworkManifest) {
    $stagedArtwork = Join-Path (Split-Path $PSScriptRoot -Parent) 'build\arena-artwork\redistribution.csv'
    if ([IO.File]::Exists($stagedArtwork)) { $ArenaArtworkManifest = $stagedArtwork }
    else { Write-Warning 'No staged arena artwork: Freeplay map pictures will be missing. Run tools\New-ArenaArtwork.ps1 first.' }
}

$headerPath = Join-Path $PSScriptRoot 'src\AscendTraining.h'
$headerText = [IO.File]::ReadAllText($headerPath)
$versionMatch = [regex]::Match($headerText, 'powerShotsVersion\s*=\s*"([^"]+)"')
if (-not $versionMatch.Success) {
    throw "Could not read powerShotsVersion from $headerPath"
}
$version = $versionMatch.Groups[1].Value

$installerPath = Join-Path $PSScriptRoot 'Install-Ascend.ps1'
$installerText = [IO.File]::ReadAllText($installerPath)
$installerVersionMatch = [regex]::Match($installerText, '\$version\s*=\s*''([^'']+)''')
if (-not $installerVersionMatch.Success -or $installerVersionMatch.Groups[1].Value -ne $version) {
    throw "Install-Ascend.ps1 version does not match AscendTraining.h ($version)."
}

$setupCsPath = Join-Path $PSScriptRoot 'installer\SetupInstaller.cs'
$setupCsText = [IO.File]::ReadAllText($setupCsPath)
$setupVersionMatch = [regex]::Match($setupCsText, 'ProductVersion\s*=\s*"([^"]+)"')
if (-not $setupVersionMatch.Success -or $setupVersionMatch.Groups[1].Value -ne $version) {
    throw "installer\SetupInstaller.cs ProductVersion does not match AscendTraining.h ($version)."
}

if (-not [IO.File]::Exists($DllPath)) {
    throw "Built DLL not found at $DllPath. Run the Release build before packaging."
}
if (-not $HubPath) {
    $HubPath = Join-Path (Split-Path $DllPath -Parent) 'Ascend\Ascend.exe'
}
if (-not [IO.File]::Exists($HubPath)) {
    throw "Built Ascend app not found at $HubPath. Build ascend_hub before packaging."
}

$dllTime = (Get-Item -LiteralPath $DllPath).LastWriteTimeUtc
$newerSource = Get-ChildItem -Path (Join-Path $PSScriptRoot 'src'), (Join-Path $PSScriptRoot 'CMakeLists.txt'), (Join-Path $PSScriptRoot 'sharable_features.cmake') -File -Recurse |
    Where-Object { $_.LastWriteTimeUtc -gt $dllTime } |
    Select-Object -First 1
if ($newerSource) {
    throw "Source file $($newerSource.Name) is newer than $DllPath. Rebuild the Release DLL before packaging."
}

$hubTime = (Get-Item -LiteralPath $HubPath).LastWriteTimeUtc
$newerHub = Get-ChildItem -Path (Join-Path $PSScriptRoot 'hub') -File -Recurse |
    Where-Object { $_.LastWriteTimeUtc -gt $hubTime } |
    Select-Object -First 1
if ($newerHub) {
    throw "Hub source file $($newerHub.Name) is newer than $HubPath. Rebuild ascend_hub before packaging."
}

$versionTag = $version + [char]0
if (-not [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($DllPath)).Contains($versionTag)) {
    throw "Built DLL at $DllPath does not contain version tag $version."
}
$dllText = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($DllPath))
if (-not $dllText.Contains('BETTER_TRAINING_SHARABLE_BUILD_NO_DEFENSE_GROUND_MATCH_DAILY_FLAG') -or $dllText.Contains('BETTER_TRAINING_DEVELOPER_BUILD')) {
    throw "Refusing to package ${DllPath}: it does not match the selected sharable feature profile."
}

$parentDir = Split-Path $PSScriptRoot -Parent
$publishDir = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'Better Training'
if (-not $OutputZip) {
    $OutputZip = Join-Path $parentDir "Ascend-$version.zip"
}
if (-not $OutputExe) {
    [IO.Directory]::CreateDirectory($publishDir) | Out-Null
    $OutputExe = Join-Path $publishDir "Ascend-$version-Setup.exe"
}

$stageParent = Join-Path ([IO.Path]::GetTempPath()) ("bt-pkg-" + [guid]::NewGuid().ToString('N'))
$buildParent = Join-Path ([IO.Path]::GetTempPath()) ("bt-pkg-tools-" + [guid]::NewGuid().ToString('N'))
$stageRoot = Join-Path $stageParent "Ascend-$version"
$tempZip = $OutputZip + '.tmp'
$tempExe = $OutputExe + '.tmp'
try {
    [IO.Directory]::CreateDirectory($stageRoot) | Out-Null
    [IO.Directory]::CreateDirectory($buildParent) | Out-Null

    # Built fresh, and tested, so Setup and the ZIP both carry the current engine.
    $isPlaytest = $dllText.Contains('BETTER_TRAINING_SHARABLE_BUILD_NO_DEFENSE_GROUND_MATCH_DAILY_FLAG_PLAYTEST')
    $launcherExe = Join-Path $buildParent 'launcher\AscendLauncher.exe'
    & (Join-Path $PSScriptRoot 'launcher\Build-Launcher.ps1') -Output $launcherExe -Playtest:$isPlaytest | Select-Object -Last 1
    if (-not [IO.File]::Exists($launcherExe)) { throw 'The launcher was not built.' }

    foreach ($file in @('Install.cmd', 'Install-Ascend.ps1', 'README.md')) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination (Join-Path $stageRoot $file) -Force
    }
    Copy-Item -LiteralPath $DllPath -Destination (Join-Path $stageRoot 'AscendTraining.dll') -Force
    Copy-Item -LiteralPath $HubPath -Destination (Join-Path $stageRoot 'Ascend.exe') -Force
    Copy-Item -LiteralPath $launcherExe -Destination (Join-Path $stageRoot 'AscendEngine.exe') -Force

    $assetsSrc = Join-Path $PSScriptRoot 'assets'
    $assetsDst = Join-Path $stageRoot 'assets'
    [IO.Directory]::CreateDirectory($assetsDst) | Out-Null
    Get-ChildItem -LiteralPath $assetsSrc | Where-Object { $_.Name -notin @('bots', 'GroundGame.png', 'GroundGameHud.png', 'BetterTrainingOffenceHud.png', 'AscendArenaPreviews', 'AscendArenaArtwork') } |
        Copy-Item -Destination $assetsDst -Recurse -Force
    Copy-ReleaseArenaArtwork $ArenaArtworkManifest $assetsDst

    if ([IO.File]::Exists($tempZip)) { [IO.File]::Delete($tempZip) }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [IO.Compression.CompressionLevel]$level = [IO.Compression.CompressionLevel]::Optimal
    [IO.Compression.ZipFile]::CreateFromDirectory($stageParent, $tempZip, $level, $false)
    & (Join-Path $PSScriptRoot 'installer\Test-Setup.ps1') -Folder (Join-Path $buildParent 'setup-tests') -Playtest:$isPlaytest | Select-Object -Last 1

    $logoPng = Join-Path $assetsSrc 'Ascend.png'
    # Setup wears the app's own icon: the logo in the default Menu Color, see-through around it.
    $icon = Join-Path (Split-Path $launcherExe -Parent) 'review\Ascend.ico'

    $csc = 'C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe'
    if (-not [IO.File]::Exists($csc)) {
        throw "Could not find .NET Framework compiler at $csc"
    }
    $manifest = Join-Path $PSScriptRoot 'installer\app.manifest'
    $fwDir = Split-Path $csc -Parent
    $cscArgs = @('/nologo', '/target:winexe', '/platform:x64', '/optimize+',
        "/win32manifest:$manifest",
        "/win32icon:$icon",
        "/out:$tempExe",
        "/resource:$tempZip,Ascend.Payload.zip",
        "/resource:$logoPng,Ascend.Logo.png",
        "/resource:$launcherExe,Ascend.Launcher.exe",
        "/reference:$fwDir\System.IO.Compression.dll",
        "/reference:$fwDir\System.IO.Compression.FileSystem.dll",
        "/reference:$fwDir\System.Windows.Forms.dll",
        "/reference:$fwDir\System.Drawing.dll",
        $setupCsPath)
    if ($isPlaytest) { $cscArgs = @('-define:PLAYTEST') + $cscArgs }
    & $csc @cscArgs
    if ($LASTEXITCODE -ne 0 -or -not [IO.File]::Exists($tempExe)) {
        throw 'Failed to compile Setup executable.'
    }

    if ([IO.File]::Exists($OutputZip)) { [IO.File]::Delete($OutputZip) }
    [IO.File]::Move($tempZip, $OutputZip)
    if ([IO.File]::Exists($OutputExe)) { [IO.File]::Delete($OutputExe) }
    [IO.File]::Move($tempExe, $OutputExe)

    $zipHash = (Get-FileHash -LiteralPath $OutputZip -Algorithm SHA256).Hash
    $zipSize = (Get-Item -LiteralPath $OutputZip).Length
    Write-Output "Created $OutputZip ($zipSize bytes, SHA256=$zipHash)"

    $exeHash = (Get-FileHash -LiteralPath $OutputExe -Algorithm SHA256).Hash
    $exeSize = (Get-Item -LiteralPath $OutputExe).Length
    Write-Output "Created $OutputExe ($exeSize bytes, SHA256=$exeHash)"
} finally {
    if ([IO.File]::Exists($tempZip)) { [IO.File]::Delete($tempZip) }
    if ([IO.File]::Exists($tempExe)) { [IO.File]::Delete($tempExe) }
    if ([IO.Directory]::Exists($stageParent)) { Remove-Item -LiteralPath $stageParent -Recurse -Force }
    if ([IO.Directory]::Exists($buildParent)) { Remove-Item -LiteralPath $buildParent -Recurse -Force }
}
