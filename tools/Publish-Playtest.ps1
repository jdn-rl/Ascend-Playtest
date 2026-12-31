# Builds, tests, packages, signs and publishes the Playtest edition. Installed copies then offer the update.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\Publish-Playtest.ps1 -Notes "What changed"
#
# Run it on the playtest branch with everything committed. It raises the version itself when the current one is
# already out. -BuildOnly stops after the signed files are made and uploads nothing.
# Uploads use the GitHub sign-in Git has stored on this PC. The working repository stays private; the installer,
# its signed description and a clean copy of the source (tools\Publish-Source.ps1) go to the public one.
param(
    [Parameter(Mandatory)][string]$Notes,
    [switch]$BuildOnly
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'   # Windows PowerShell's progress bar makes transfers crawl.
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$public = 'jdn-rl/Ascend-Playtest'
$asset = 'Ascend-Playtest-Setup.exe'       # One name for every version, so the download link never changes.

$repo = Split-Path $PSScriptRoot -Parent
function Invoke-Git {
    $output = & git -C $repo @args
    if ($LASTEXITCODE) { throw "git $($args -join ' ') failed." }
    $output
}
# The workspace holds what Git doesn't: ImGui, the arena pictures and build output.
$common = Invoke-Git rev-parse --path-format=absolute --git-common-dir
$workspace = Split-Path (Split-Path ([IO.Path]::GetFullPath($common)) -Parent) -Parent
$out = Join-Path $workspace 'build\publish\out'
$release = Join-Path $workspace 'build\publish\release'
$artwork = Join-Path $workspace 'build\arena-artwork\redistribution.csv'
$imgui = Join-Path $workspace 'build\ui\imgui'
$sdk = Join-Path $env:APPDATA 'bakkesmod\bakkesmod\bakkesmodsdk'

if ($Notes -match "[`r`n]") { throw 'Keep the notes on one line.' }
if (Invoke-Git status --porcelain) { throw 'Commit or remove the changes in this checkout first, so what testers get is what Git holds.' }
$branch = Invoke-Git branch --show-current
if (-not $BuildOnly -and $branch -ne 'playtest') { throw "Publish from the playtest branch, not $branch." }
foreach ($needed in $artwork, $imgui, $sdk) {
    if (-not (Test-Path -LiteralPath $needed)) { throw "Missing $needed. A release without it would be incomplete." }
}

$headers = $null
function Connect-GitHub {
    # Handed over as a file: piping it can prepend a byte-order mark, which Git refuses.
    $ask = [IO.Path]::GetTempFileName()
    try {
        [IO.File]::WriteAllText($ask, "protocol=https`nhost=github.com`n`n")
        $reply = & cmd /c "git credential fill < `"$ask`""
    } finally { Remove-Item -LiteralPath $ask -Force }
    $token = ($reply | Where-Object { $_ -like 'password=*' }) -replace '^password=', ''
    if (-not $token) { throw 'Git has no GitHub sign-in stored on this PC.' }
    $script:headers = @{ Authorization = "Bearer $token"; 'User-Agent' = 'ascend-publish'; Accept = 'application/vnd.github+json' }
}
function Invoke-GitHub($method, $url, $body) {
    if ($url -notlike 'https://*') { $url = "https://api.github.com/repos/$public/$url" }
    $request = @{ Method = $method; Uri = $url; Headers = $headers; UseBasicParsing = $true }
    if ($body) { $request.Body = [Text.Encoding]::UTF8.GetBytes(($body | ConvertTo-Json)); $request.ContentType = 'application/json' }
    Invoke-RestMethod @request
}

$versionPattern = 'powerShotsVersion\s*=\s*"(\d+\.\d+\.\d+)"'
$header = Join-Path $repo 'src\AscendTraining.h'
if ([IO.File]::ReadAllText($header) -notmatch $versionPattern) { throw 'Could not read the version from AscendTraining.h.' }
$version = [version]$Matches[1]

# What testers have now. A newer release must hold everything it did.
$latest = $null
if (-not $BuildOnly) {
    Connect-GitHub
    $latest = @(Invoke-GitHub Get 'releases?per_page=20' | ForEach-Object { $_ } | Where-Object { -not $_.draft -and $_.tag_name -like 'v*' })[0]   # Not the maps release.
    if ($latest) {
        if ($latest.body -notmatch 'Source: ([0-9a-f]{40})') { throw "Release $($latest.tag_name) doesn't say which source it came from." }
        & git -C $repo merge-base --is-ancestor $Matches[1] HEAD
        if ($LASTEXITCODE) { throw "This checkout lacks work that is in $($latest.tag_name). Merge it first, or testers would lose it." }
    }
}

$changed = @()
if ($latest) {
    $published = [version]$latest.tag_name.TrimStart('v')
    if ($version -le $published) {
        $version = New-Object Version $published.Major, $published.Minor, ($published.Build + 1)
        $edits = @{
            'src\AscendTraining.h'        = @($versionPattern)
            'Install-Ascend.ps1'          = @('\$version\s*=\s*''(\d+\.\d+\.\d+)''')
            'installer\SetupInstaller.cs' = @('AssemblyVersion\("(\d+\.\d+\.\d+)\.0"', 'AssemblyFileVersion\("(\d+\.\d+\.\d+)\.0"', 'ProductVersion\s*=\s*"(\d+\.\d+\.\d+)"')
        }
        foreach ($file in $edits.Keys) {
            $path = Join-Path $repo $file
            $bom = [IO.File]::ReadAllBytes($path)[0] -eq 0xEF
            $text = [IO.File]::ReadAllText($path)
            foreach ($pattern in $edits[$file]) {
                $found = [regex]::Match($text, $pattern)
                if (-not $found.Success) { throw "No version to raise in $file." }
                $part = $found.Groups[1]
                $text = $text.Substring(0, $part.Index) + $version.ToString(3) + $text.Substring($part.Index + $part.Length)
            }
            [IO.File]::WriteAllText($path, $text, (New-Object Text.UTF8Encoding $bom))
            $changed += $file
        }
    }
}
$name = $version.ToString(3)

try {
    Write-Output "Building and testing Ascend Playtest $name..."
    $studio = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
    $cmake = Join-Path $studio 'Common7\IDE\CommonExtensions\Microsoft\CMake'
    # A build folder remembers which checkout it was made from, and refuses any other.
    $cache = Join-Path $out 'CMakeCache.txt'
    if ((Test-Path -LiteralPath $cache) -and -not (Select-String -LiteralPath $cache -SimpleMatch "CMAKE_HOME_DIRECTORY:INTERNAL=$($repo -replace '\\','/')" -Quiet)) {
        Remove-Item -LiteralPath $out -Recurse -Force
    }
    New-Item -ItemType Directory -Force $out, $release | Out-Null
    $script = Join-Path $release 'build.cmd'
    @"
@echo off
call "$studio\VC\Auxiliary\Build\vcvars64.bat" >nul
set "PATH=$cmake\CMake\bin;$cmake\Ninja;%PATH%"
cmake -S "$repo" -B "$out" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBT_DEV_BUILD=OFF -DBT_PLAYTEST_BUILD=ON "-DBAKKESMOD_SDK=$($sdk -replace '\\','/')" "-DBAKKESMOD_IMGUI=$($imgui -replace '\\','/')" >nul || exit /b 1
cmake --build "$out" -j 6 || exit /b 1
rem Bot Matches aren't in this edition, and the SSL bot's runtime DLL isn't kept in Git.
ctest --test-dir "$out" --output-on-failure -E "^question_bot_tests" || exit /b 1
"@ | Set-Content -LiteralPath $script -Encoding Default
    # Children inherit this, so a build never fights the game for the processor.
    $self = Get-Process -Id $PID
    $priority = $self.PriorityClass
    $self.PriorityClass = 'BelowNormal'
    try { & cmd /c $script } finally { $self.PriorityClass = $priority }
    if ($LASTEXITCODE) { throw 'The build or a test failed, so nothing was published.' }

    $setup = Join-Path $release "Ascend-$name-Playtest-Setup.exe"
    $zip = Join-Path $release "Ascend-$name-Playtest.zip"
    & (Join-Path $repo 'Package-Release.ps1') -DllPath (Join-Path $out 'AscendTraining.dll') -OutputExe $setup -OutputZip $zip `
        -ArenaArtworkManifest $artwork
    if (-not (Test-Path -LiteralPath $setup)) { throw 'Setup was not made.' }

    # Nothing about this PC or its owner may ship: the profile path, or an email address the project's notes mention.
    $private = @("Users\$env:USERNAME", "Users/$env:USERNAME")
    $private += Get-ChildItem -LiteralPath $repo -Filter *.md |
        ForEach-Object { [regex]::Matches([IO.File]::ReadAllText($_.FullName), '[\w.+-]+@gmail\.com') } | ForEach-Object Value | Sort-Object -Unique
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::OpenRead($zip)
    try {
        foreach ($entry in $archive.Entries | Where-Object { $_.Name -and $_.Name -notmatch '\.(udk|mp4|png|wav|pak|ttf)$' }) {
            $memory = New-Object IO.MemoryStream
            $stream = $entry.Open()
            try { $stream.CopyTo($memory) } finally { $stream.Dispose() }
            $bytes = $memory.ToArray()
            $texts = [Text.Encoding]::ASCII.GetString($bytes), [Text.Encoding]::Unicode.GetString($bytes),
                $(if ($bytes.Length -gt 1) { [Text.Encoding]::Unicode.GetString($bytes, 1, $bytes.Length - 1) })
            foreach ($secret in $private) {
                foreach ($text in $texts) {
                    if ($text -and $text.IndexOf($secret, [StringComparison]::OrdinalIgnoreCase) -ge 0) {
                        throw "$($entry.FullName) contains personal details of this PC's owner, so nothing was published."
                    }
                }
            }
        }
    } finally { $archive.Dispose() }

    $update = Join-Path $release 'update'
    if (Test-Path -LiteralPath $update) { Remove-Item -LiteralPath $update -Recurse -Force }
    & (Join-Path $PSScriptRoot 'New-Update.ps1') -SetupExe $setup -Notes $Notes -Name $asset -OutputDirectory $update
} catch {
    if ($changed) { Invoke-Git checkout -- @changed }
    throw
}

if ($BuildOnly) {
    Write-Output "Built and signed $name in $release. Nothing was uploaded."
    return
}

if ($changed) {
    $env:GIT_AUTHOR_NAME = $env:GIT_COMMITTER_NAME = 'jdn-rl'
    $env:GIT_AUTHOR_EMAIL = $env:GIT_COMMITTER_EMAIL = '365397280+jdn-rl@users.noreply.github.com'
    Invoke-Git commit -q -m "Playtest $name" -- @changed
}
$source = Invoke-Git rev-parse HEAD
Invoke-Git push -q origin playtest
# The public source goes up first, so the release's tag points at the code it was built from.
Write-Output 'Publishing the source...'
$publicSource = @(& (Join-Path $PSScriptRoot 'Publish-Source.ps1') -Version $name)[-1]
if ($publicSource -notmatch '^[0-9a-f]{40}$') { throw 'The source was not published, so there is no release.' }

# A draft until both files are up, so nobody is ever offered half a release.
$draft = Invoke-GitHub Post 'releases' @{ tag_name = "v$name"; name = "Ascend Playtest $name"; body = "$Notes`n`nSource: $source"; target_commitish = $publicSource; draft = $true }
$uploads = $draft.upload_url -replace '\{.*\}$', ''
foreach ($file in $asset, 'update.txt') {
    Write-Output "Uploading $file..."
    Invoke-RestMethod -Method Post -Uri "${uploads}?name=$file" -Headers $headers -ContentType 'application/octet-stream' `
        -InFile (Join-Path $update $file) -TimeoutSec 3600 -UseBasicParsing | Out-Null
}
Invoke-GitHub Patch "releases/$($draft.id)" @{ draft = $false; make_latest = 'true' } | Out-Null

$download = "https://github.com/$public/releases/latest/download"
$served = Join-Path $release 'served-update.txt'
Invoke-WebRequest -UseBasicParsing -Uri "$download/update.txt" -OutFile $served
if ((Get-FileHash -LiteralPath $served).Hash -ne (Get-FileHash -LiteralPath (Join-Path $update 'update.txt')).Hash) {
    throw "Published v$name, but the download page isn't serving it yet. Check https://github.com/$public/releases."
}
Write-Output "Published Ascend Playtest $name. Download link: $download/$asset"
