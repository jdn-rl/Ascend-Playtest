param(
    [string]$BakkesModFolder,
    [switch]$SkipAutoLoad
)

$ErrorActionPreference = 'Stop'
$version = '0.6.46'

function Resolve-BakkesModFolder([string]$Requested) {
    if ($Requested) { return $Requested }
    $defaultPath = Join-Path $env:APPDATA 'bakkesmod\bakkesmod'
    if ([IO.Directory]::Exists((Join-Path $defaultPath 'plugins'))) { return $defaultPath }
    foreach ($regPath in @('HKCU:\SOFTWARE\BakkesMod\AppPath', 'HKCU:\Software\BakkesMod')) {
        $props = Get-ItemProperty -LiteralPath $regPath -ErrorAction SilentlyContinue
        if ($props) {
            foreach ($propName in @('BakkesModPath', 'AppPath', 'Path')) {
                $candidate = $props.$propName
                if ($candidate -and [IO.Directory]::Exists((Join-Path $candidate 'plugins'))) {
                    return $candidate
                }
            }
        }
    }
    return $defaultPath
}

$BakkesModFolder = Resolve-BakkesModFolder $BakkesModFolder
$plugins = Join-Path $BakkesModFolder 'plugins'
$data = Join-Path $BakkesModFolder 'data'
$cfg = Join-Path $BakkesModFolder 'cfg'
$source = Join-Path $PSScriptRoot 'AscendTraining.dll'
$destination = Join-Path $plugins 'AscendTraining.dll'
$assetsRoot = Join-Path $PSScriptRoot 'assets'

if (-not [IO.Directory]::Exists($plugins)) {
    throw "BakkesMod's plugins folder was not found at $plugins. Install BakkesMod from https://bakkesmod.com/download and open it once (or open File -> Open BakkesMod folder in BakkesMod and pass that path to Install.cmd)."
}
if (-not [IO.File]::Exists($source)) {
    throw "Extract the entire Ascend-$version ZIP before running Install.cmd."
}

# Remove Mark-of-the-Web (Zone.Identifier) from downloaded release files before installing.
Get-ChildItem -LiteralPath $PSScriptRoot -Recurse -File -ErrorAction SilentlyContinue |
    Unblock-File -ErrorAction SilentlyContinue

$versionTag = $version + [char]0
if (-not [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($source)).Contains($versionTag)) {
    throw "The DLL beside Install.cmd does not match version $version. Extract the full release archive into a new folder."
}

$rootAssets = @(
    'AscendTraining-packs-066.txt',
    'AerialShots.txt',
    'DoubleTapShots.txt',
    'AerialShots.png',
    'Freestyle.png',
    'Workshop.png',
    'DoubleTaps.png',
    'BetterTrainingWarmup.png',
    'BetterTrainingStats.png',
    'AscendClock.png',
    'AscendHistory.png',
    'AscendInfo.png',
    'AscendGlow.png',
    'BetterTrainingLab.png',
    'BetterTrainingBenchmark.png',
    'Freeplay.png',
    'Rings.png',
    'BootstrapIcons-LICENSE.txt',
    'PowerShotsHUD.png',
    'AscendBoardHUD.png',
    'AscendScoreFont.png',
    'BetterTrainingHudPlates.png',
    'PowerShotsPanel.png',
    'PowerShotsTrail.png',
    'PowerShotsStriker.png',
    'BetterTrainingCap.png',
    'Ascend.png',
    'AscendAccent.png',
    'AscendHud.png',
    'AscendWordmarkHud.png',
    'StrikerHud.png',
    'DoubleTapsHud.png',
    'AerialShotsHud.png',
    'FreeplayHud.png',
    'WarmupHud.png',
    'BetterTrainingCustomTraining.png',
    'BetterTrainingHeadings.png',
    'BetterTrainingKeyboard.png',
    'BetterTrainingLeftStick.png',
    'BetterTrainingMouse.png',
    'BetterTrainingRightStick.png',
    'BetterTrainingSettings.png',
    'Kenney-CC0.txt',
      'BetterTrainingFireEmoji.png',
      'BetterTrainingIceEmoji.png',
      'Twemoji-ATTRIBUTION.txt',
    'BetterTrainingShortcut.png',
    'BetterTrainingTrophy.png',
    'BarlowSemiCondensed-SemiBold.ttf',
    'BarlowSemiCondensed-Bold.ttf',
    'Barlow-OFL.txt'
)
$rankAssets = @(
    'Bronze1.png',
    'Bronze2.png',
    'Bronze3.png',
    'Silver1.png',
    'Silver2.png',
    'Silver3.png',
    'Gold1.png',
    'Gold2.png',
    'Gold3.png',
    'Platinum1.png',
    'Platinum2.png',
    'Platinum3.png',
    'Diamond1.png',
    'Diamond2.png',
    'Diamond3.png',
    'Champion1.png',
    'Champion2.png',
    'Champion3.png',
    'Grandchampion1.png',
    'Grandchampion2.png',
    'Grandchampion3.png',
    'SupersonicLegend.png'
)
$soundAssets = @(
    'open.wav',
    'move.wav',
    'accept.wav',
    'back.wav',
    'new-record.wav',
    'extend-record.wav'
)
$botAssets = @(
    'immortal-v1.bin',
    'IMMORTAL_LICENSE.txt',
    'megabyte.bin',
    'kilobyte.bin',
    'MEGABYTE_LICENSE.txt',
    'question\1v1.onnx',
    'question\2v2.onnx',
    'question\3v3.onnx',
    'question\step.onnx',
    'question\onnxruntime.dll',
    'question\LICENSE',
    'question\SOURCE.txt',
    'question\ONNXRUNTIME_LICENSE.txt',
    'question\ONNXRUNTIME_ThirdPartyNotices.txt'
)
$playStationAssets = @(
    'playstation_button_color_circle.png',
    'playstation_button_color_cross.png',
    'playstation_button_color_square.png',
    'playstation_button_color_triangle.png',
    'playstation4_button_share.png',
    'playstation4_button_options.png',
    'playstation_button_l3.png',
    'playstation_button_r3.png',
    'playstation_dpad_up.png',
    'playstation_dpad_down.png',
    'playstation_dpad_left.png',
    'playstation_dpad_right.png',
    'playstation_trigger_l1.png',
    'playstation_trigger_r1.png',
    'playstation_trigger_l2.png',
    'playstation_trigger_r2.png'
)
$dpadAssets = @('dpad_up.png', 'dpad_down.png', 'dpad_left.png', 'dpad_right.png')

$requiredPairs = New-Object 'System.Collections.Generic.List[hashtable]'
$artworkSource = Join-Path $assetsRoot 'AscendArenaArtwork'
$artworkDestination = Join-Path $data 'AscendArenaArtwork'
$artworkManifest = Join-Path $artworkSource 'redistribution.csv'
if ([IO.File]::Exists($artworkManifest)) {
    foreach ($entry in Import-Csv -LiteralPath $artworkManifest) {
        if ($entry.File -notmatch '^[a-zA-Z0-9_]+\.png$' -or $entry.SHA256 -notmatch '^[a-fA-F0-9]{64}$') {
            throw "Invalid arena artwork entry: $($entry.File)"
        }
        $asset = Join-Path $artworkSource $entry.File
        if ((Get-FileHash -LiteralPath $asset -Algorithm SHA256).Hash -ne $entry.SHA256) {
            throw "Arena artwork does not match its manifest hash: $($entry.File)"
        }
        $requiredPairs.Add(@{ Source = $asset; Destination = (Join-Path $artworkDestination $entry.File) })
    }
    $requiredPairs.Add(@{
        Source = $artworkManifest
        Destination = (Join-Path $artworkDestination 'redistribution.csv')
    })
}
foreach ($file in $rootAssets) {
    $requiredPairs.Add(@{
        Source = (Join-Path $assetsRoot $file)
        Destination = (Join-Path $data $file)
    })
}
foreach ($file in $playStationAssets) {
    $requiredPairs.Add(@{
        Source = (Join-Path (Join-Path $assetsRoot 'KenneyPlayStation') $file)
        Destination = (Join-Path (Join-Path $data 'KenneyPlayStation') $file)
    })
}
foreach ($file in $dpadAssets) {
    $requiredPairs.Add(@{
        Source = (Join-Path (Join-Path $assetsRoot 'ControllerDpad') $file)
        Destination = (Join-Path (Join-Path $data 'ControllerDpad') $file)
    })
}
foreach ($file in $rankAssets) {
    $requiredPairs.Add(@{
        Source = (Join-Path (Join-Path $assetsRoot 'BetterTrainingRanks') $file)
        Destination = (Join-Path (Join-Path $data 'BetterTrainingRanks') $file)
    })
}
foreach ($file in $soundAssets) {
    $requiredPairs.Add(@{
        Source = (Join-Path (Join-Path $assetsRoot 'BetterTrainingMenuSounds') $file)
        Destination = (Join-Path (Join-Path $data 'BetterTrainingMenuSounds') $file)
    })
}
# Sensei's voice and faces, and the clip of each mechanic.
foreach ($folder in @('Sensei', 'MechanicsLab')) {
    $files = @(Get-ChildItem -LiteralPath (Join-Path $assetsRoot $folder) -File -ErrorAction SilentlyContinue)
    if ($files.Count -eq 0) {
        throw "The extracted release is missing assets\$folder. Extract the entire ZIP before running Install.cmd."
    }
    foreach ($file in $files) {
        $requiredPairs.Add(@{ Source = $file.FullName; Destination = (Join-Path (Join-Path $data $folder) $file.Name) })
    }
}
# Benchmark uses a category icon when a setup has no recorded preview yet.
foreach ($file in Get-ChildItem -LiteralPath (Join-Path $assetsRoot 'Benchmark') -File -Filter '*.mp4' -ErrorAction SilentlyContinue) {
    $requiredPairs.Add(@{
        Source = $file.FullName
        Destination = (Join-Path (Join-Path $data 'Benchmark') $file.Name)
    })
}
$developerBuild = -not [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($source)).Contains('BETTER_TRAINING_SHARABLE_BUILD')
if ($developerBuild) {
    foreach ($file in @('GroundGame.png', 'GroundGameHud.png', 'BetterTrainingOffence.png', 'BetterTrainingOffenceHud.png')) {
        $requiredPairs.Add(@{
            Source = (Join-Path $assetsRoot $file)
            Destination = (Join-Path $data $file)
        })
    }
}
if ([IO.Directory]::Exists((Join-Path $assetsRoot 'bots')) -or $developerBuild) {
    foreach ($file in $botAssets) {
        $requiredPairs.Add(@{
            Source = (Join-Path (Join-Path $assetsRoot 'bots') $file)
            Destination = (Join-Path (Join-Path $data 'bots') $file)
        })
    }
}

foreach ($pair in $requiredPairs) {
    if (-not [IO.File]::Exists($pair.Source)) {
        throw "The extracted release is missing $($pair.Source). Extract the entire ZIP before running Install.cmd."
    }
}

Write-Host "Installing Ascend v$version"

$staged = Join-Path $plugins ([IO.Path]::GetRandomFileName())
$backup = $staged + '.bak'
$sourceHash = (Get-FileHash -LiteralPath $source).Hash
try {
    $present = [IO.File]::Exists($destination)
    if (-not $present -or (Get-FileHash -LiteralPath $destination).Hash -ne $sourceHash) {
        [IO.File]::Copy($source, $staged)
        try {
            if ($present) {
                [IO.File]::Replace($staged, $destination, $backup)
            } else {
                [IO.File]::Move($staged, $destination)
            }
        } catch {
            throw "Could not replace $destination. Close Rocket League completely, then rerun this installer. $($_.Exception.Message)"
        }
    }
    if ($sourceHash -ne (Get-FileHash -LiteralPath $destination).Hash) {
        throw "The installed DLL could not be verified at $destination."
    }
} finally {
    if ([IO.File]::Exists($staged)) { [IO.File]::Delete($staged) }
    if ([IO.File]::Exists($backup)) {
        try { [IO.File]::Delete($backup) }
        catch { Write-Warning "Rocket League still has the previous DLL open at $backup." }
    }
}

[IO.Directory]::CreateDirectory($data) | Out-Null
[IO.Directory]::CreateDirectory((Join-Path $data 'BetterTrainingRanks')) | Out-Null
[IO.Directory]::CreateDirectory((Join-Path $data 'BetterTrainingMenuSounds')) | Out-Null
[IO.Directory]::CreateDirectory((Join-Path $data 'KenneyPlayStation')) | Out-Null
[IO.Directory]::CreateDirectory((Join-Path $data 'ControllerDpad')) | Out-Null
[IO.Directory]::CreateDirectory((Join-Path $data 'Sensei')) | Out-Null
[IO.Directory]::CreateDirectory((Join-Path $data 'MechanicsLab')) | Out-Null
if ([IO.Directory]::Exists((Join-Path $assetsRoot 'Benchmark'))) {
    [IO.Directory]::CreateDirectory((Join-Path $data 'Benchmark')) | Out-Null
}
if ([IO.File]::Exists($artworkManifest)) {
    [IO.Directory]::CreateDirectory($artworkDestination) | Out-Null
}
if ([IO.Directory]::Exists((Join-Path $assetsRoot 'bots'))) {
    [IO.Directory]::CreateDirectory((Join-Path $data 'bots\question')) | Out-Null
}

foreach ($pair in $requiredPairs) {
    [IO.File]::Copy($pair.Source, $pair.Destination, $true)
    if ((Get-FileHash -LiteralPath $pair.Source).Hash -ne (Get-FileHash -LiteralPath $pair.Destination).Hash) {
        throw "Failed to verify copied asset $($pair.Destination)."
    }
}

if (-not $SkipAutoLoad) {
    $legacyDll = Join-Path $plugins 'RLPowerShots.dll'
    if ([IO.File]::Exists($legacyDll)) {
        try { [IO.File]::Delete($legacyDll) } catch { Write-Warning "Could not remove legacy $legacyDll." }
    }
    [IO.Directory]::CreateDirectory($cfg) | Out-Null
    $pluginsCfg = Join-Path $cfg 'plugins.cfg'
    $utf8NoBom = New-Object System.Text.UTF8Encoding($false)
    $existingText = if ([IO.File]::Exists($pluginsCfg)) {
        [IO.File]::ReadAllText($pluginsCfg, $utf8NoBom)
    } else {
        ''
    }
    $lines = $existingText -split "\r?\n"
    $filtered = @()
    $removedLegacy = $false
    foreach ($line in $lines) {
        if ($line -match '^\s*plugin\s+load\s+rlpowershots\s*(?:$|//|#)') {
            $removedLegacy = $true
            continue
        }
        $filtered += $line
    }
    $cleanedText = ($filtered -join "`r`n")
    $hasEntry = $false
    foreach ($line in $filtered) {
        if ($line -match '^\s*plugin\s+load\s+ascendtraining\s*(?:$|//|#)') {
            $hasEntry = $true
            break
        }
    }
    if (-not $hasEntry) {
        $separator = if ($cleanedText.Length -eq 0 -or $cleanedText.EndsWith("`n")) { '' } else { "`r`n" }
        [IO.File]::WriteAllText($pluginsCfg, $cleanedText + $separator + "plugin load ascendtraining`r`n", $utf8NoBom)
        Write-Host "Enabled auto-load in $pluginsCfg"
    } elseif ($removedLegacy) {
        [IO.File]::WriteAllText($pluginsCfg, $cleanedText, $utf8NoBom)
    }
}

Write-Host "Installed and verified Ascend v$version at $destination"
Write-Host 'Launch Rocket League without Easy Anti-Cheat and press F4 (or hold Back/Select on controller) to open Ascend.'
