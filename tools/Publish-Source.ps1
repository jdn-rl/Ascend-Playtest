# Puts the source of the Playtest edition on the public download page, without history or private notes.
# Publish-Playtest.ps1 runs it for every release, so the public code always matches the installer.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\Publish-Source.ps1 -Version 1.2.3
#
# Only what is listed below goes out, so a new note or folder stays private until it is added here.
# -StageOnly <folder> writes the public files there and uploads nothing.
# The last line it prints is the public commit the files are in.
param(
    [string]$Version,
    [string]$StageOnly
)
$ErrorActionPreference = 'Stop'

$public = 'https://github.com/jdn-rl/Ascend-Playtest.git'
$folders = 'src', 'hub', 'launcher', 'installer', 'tests', 'tools', 'third_party', 'assets', 'public',
    'rlbot_harness/GroundGameBot.h'
$files = '.gitattributes', '.gitignore', 'CMakeLists.txt', 'sharable_features.cmake', 'Import-MenuSounds.ps1',
    'Import-PowerShots.ps1', 'Install-Ascend.ps1', 'Install.cmd', 'Package-Release.ps1'
# Inside those folders: this PC's backup and sync scripts, and the files of bots that aren't published.
$leftOut = 'tools/Backup-Ascend.ps1', 'tools/Sync-Ascend.ps1', 'tools/Link-ProjectChecklist.ps1',
    'assets/bots/question/*.onnx', 'assets/bots/question/ONNXRUNTIME_ThirdPartyNotices.txt'
$contact = 'contact.jdn.rl@gmail.com'

$repo = Split-Path $PSScriptRoot -Parent
# Spell git's -f as --force: PowerShell would read it as this function's -folder.
function Invoke-Git([string]$folder) {
    $output = & git -C $folder @args
    if ($LASTEXITCODE) { throw "git $($args -join ' ') failed." }
    $output
}

if (-not $StageOnly -and -not $Version) { throw 'Say which version this source is with -Version.' }
$common = Invoke-Git $repo rev-parse --path-format=absolute --git-common-dir
$workspace = Split-Path (Split-Path ([IO.Path]::GetFullPath($common)) -Parent) -Parent
$stage = if ($StageOnly) { [IO.Path]::GetFullPath($StageOnly) } else { Join-Path $workspace 'build\publish\source-stage' }
if ($StageOnly -and (Test-Path -LiteralPath $stage)) { throw "$stage already exists. Give -StageOnly a folder that doesn't." }
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Force $stage | Out-Null

# What Git holds, so nothing that is only lying in the folder can slip in.
$zip = "$stage.zip"
$paths = @($folders) + $files + ($leftOut | ForEach-Object { ":(exclude,glob)$_" })
Invoke-Git $repo archive --format=zip -o $zip HEAD @paths
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::ExtractToDirectory($zip, $stage)
Remove-Item -LiteralPath $zip -Force
Get-ChildItem -LiteralPath (Join-Path $stage 'public') | Move-Item -Destination $stage
Remove-Item -LiteralPath (Join-Path $stage 'public') -Force

# Nothing about this PC or its owner, and no keys or tokens.
$private = @("Users\$env:USERNAME", "Users/$env:USERNAME")
$private += Get-ChildItem -LiteralPath $repo -Filter *.md |
    ForEach-Object { [regex]::Matches([IO.File]::ReadAllText($_.FullName), '[\w.+-]+@gmail\.com') } |
    ForEach-Object Value | Sort-Object -Unique | Where-Object { $_ -ne $contact }
# The game account of this PC, as Rocket League's own logs name it. The game holds its log open while it runs.
$documents = [Environment]::GetFolderPath('MyDocuments')
$private += Get-ChildItem -Path (Join-Path $documents 'My Games\Rocket League\TAGame\Logs\Launch*.log') -ErrorAction SilentlyContinue |
    ForEach-Object { [regex]::Matches("$(Get-Content -LiteralPath $_.FullName -Raw)", '-epic(?:username|userid)="?([^" \r\n]+)') } |
    ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique | Where-Object { $_.Length -ge 4 }
# Written in pieces, so this script doesn't match itself.
$secrets = ('ghp' + '_[A-Za-z0-9]{30,}'), ('github' + '_pat_[A-Za-z0-9_]{30,}'), ('-----BEGIN [A-Z ]*PRIVATE ' + 'KEY'),
    ('<D>[A-Za-z0-9+/=]{100,}</' + 'D>')
foreach ($file in Get-ChildItem -LiteralPath $stage -Recurse -File -Force) {
    if ($file.Extension -in '.png', '.mp4', '.wav', '.pak', '.ttf', '.bin', '.jpg', '.mp3', '.ogg') { continue }
    $text = [IO.File]::ReadAllText($file.FullName)
    $name = $file.FullName.Substring($stage.Length + 1)
    foreach ($value in $private) {
        if ($text.IndexOf($value, [StringComparison]::OrdinalIgnoreCase) -ge 0) {
            throw "$name contains personal details of this PC's owner, so no source was published."
        }
    }
    foreach ($pattern in $secrets) {
        if ($text -match $pattern) { throw "$name looks like it holds a key or token, so no source was published." }
    }
}
foreach ($needed in 'LICENSE', 'LICENSE-EXCEPTION.md', 'README.md', 'CREDITS.md', 'CMakeLists.txt', 'src\AscendTraining.h') {
    if (-not (Test-Path -LiteralPath (Join-Path $stage $needed))) { throw "The public copy lacks $needed." }
}
if ($StageOnly) {
    Write-Output "Public files written to $stage. Nothing was uploaded."
    return
}

# This clone exists only to be overwritten.
$clone = Join-Path $workspace 'build\publish\source-repo'
if (-not (Test-Path -LiteralPath (Join-Path $clone '.git'))) {
    & git clone -q $public $clone
    if ($LASTEXITCODE) { throw 'Could not copy the public page.' }
}
Invoke-Git $clone fetch -q origin main
Invoke-Git $clone checkout -q --force -B main origin/main
Invoke-Git $clone rm -r -q --ignore-unmatch .
Invoke-Git $clone clean -q --force -d -x
Copy-Item -Path (Join-Path $stage '*') -Destination $clone -Recurse -Force
Invoke-Git $clone add -A --force
if (Invoke-Git $clone status --porcelain) {
    $env:GIT_AUTHOR_NAME = $env:GIT_COMMITTER_NAME = 'jdn-rl'
    $env:GIT_AUTHOR_EMAIL = $env:GIT_COMMITTER_EMAIL = '365397280+jdn-rl@users.noreply.github.com'
    Invoke-Git $clone commit -q -m "Source of Ascend Playtest $Version"
    Invoke-Git $clone push -q origin main
}
Remove-Item -LiteralPath $stage -Recurse -Force
Invoke-Git $clone rev-parse HEAD
