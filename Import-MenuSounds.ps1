param(
    [Parameter(Mandatory)][string]$RocketLeagueFolder,
    [Parameter(Mandatory)][string]$Decoder,
    [string]$DataFolder = (Join-Path $env:APPDATA 'bakkesmod\bakkesmod\data')
)

$ErrorActionPreference = 'Stop'
$bank = (Resolve-Path -LiteralPath (Join-Path $RocketLeagueFolder 'TAGame\CookedPCConsole\SFX_UI_MainMenu.bnk')).Path
$decoderPath = (Resolve-Path -LiteralPath $Decoder).Path
$metadata = (& $decoderPath -m -s 1 -S 0 $bank) -join "`n"
if ($LASTEXITCODE -ne 0) { throw 'Could not read the installed Rocket League menu sound bank.' }
$streams = @{}
foreach ($match in [regex]::Matches($metadata, '(?m)^stream index: (\d+)\s+stream name: (\d+)\s*$')) {
    $streams[$match.Groups[2].Value] = [int]$match.Groups[1].Value
}

# Matched to the native menu's movement, confirmation, and back actions.
$cues = [ordered]@{ move = '103333432'; accept = '550648008'; back = '868647868' }
$stage = New-Item -ItemType Directory -Path ([IO.Path]::Combine([IO.Path]::GetTempPath(), [guid]::NewGuid().ToString()))
try {
    foreach ($name in $cues.Keys) {
        $index = $streams[$cues[$name]]
        if (!$index) { throw "Could not find the Rocket League $name cue in this version of the bank." }
        $out = Join-Path $stage.FullName "$name.wav"
        & $decoderPath -i -W 1 -s $index -o $out $bank | Out-Null
        if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $out -PathType Leaf)) {
            throw "Could not decode the Rocket League $name cue."
        }
    }
    $destination = New-Item -ItemType Directory -Force -Path (Join-Path $DataFolder 'BetterTrainingMenuSounds')
    foreach ($name in $cues.Keys) {
        Copy-Item -LiteralPath (Join-Path $stage.FullName "$name.wav") -Destination $destination.FullName -Force
    }
    Copy-Item -LiteralPath (Join-Path $stage.FullName 'accept.wav') -Destination (Join-Path $destination.FullName 'open.wav') -Force
} finally {
    foreach ($name in $cues.Keys) {
        $out = Join-Path $stage.FullName "$name.wav"
        if (Test-Path -LiteralPath $out) { Remove-Item -LiteralPath $out }
    }
    Remove-Item -LiteralPath $stage.FullName
}
