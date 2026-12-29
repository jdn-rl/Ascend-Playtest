# Builds AscendLauncher.exe with the .NET Framework compiler that ships with Windows, after running its tests.
# The result needs no runtime or install: everything is inside the one file.
param(
    [string]$Output = (Join-Path $PSScriptRoot '..\..\build\launcher\AscendLauncher.exe'),
    [switch]$Playtest
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$Output = [IO.Path]::GetFullPath($Output)
$folder = Split-Path $Output -Parent
New-Item -ItemType Directory -Force $folder | Out-Null

$framework = 'C:\Windows\Microsoft.NET\Framework64\v4.0.30319'
$shared = @('/nologo', '/platform:x64', '/optimize+', '/warnaserror+', "/reference:$framework\System.Web.Extensions.dll")
if ($Playtest) { $shared += '/define:PLAYTEST' }
foreach ($asset in @{ 'Ascend.png' = 'Ascend.png'; 'AscendWordmarkHud.png' = 'Wordmark.png'
        'BetterTrainingCustomTraining.png' = 'Offline.png'; 'BetterTrainingOffence.png' = 'Online.png'
        'BetterTrainingSettings.png' = 'Settings.png'; 'KenneyPlayStation\playstation4_button_share.png' = 'Share.png'
        'BarlowSemiCondensed-SemiBold.ttf' = 'BarlowSemiCondensed-SemiBold.ttf'; 'BarlowSemiCondensed-Bold.ttf' = 'BarlowSemiCondensed-Bold.ttf' }.GetEnumerator()) {
    $shared += "/resource:$(Join-Path $repo "assets\$($asset.Key)"),$($asset.Value)"
}
$sources = 'Switcher.cs', 'Stores.cs', 'WindowsHost.cs', 'Preferences.cs', 'GameConfig.cs', 'StartMenu.cs', 'Controls.cs', 'Controllers.cs', 'InGameButton.cs', 'SwitchCard.cs', 'MatchCard.cs', 'Engine.cs', 'Updates.cs', 'UpdateSource.cs', 'LauncherApp.cs' | ForEach-Object { Join-Path $PSScriptRoot $_ }
# The launcher and the plugin ship together, so they share a version.
$header = [IO.File]::ReadAllText((Join-Path $repo 'src\AscendTraining.h'))
if ($header -notmatch 'powerShotsVersion\s*=\s*"(\d+\.\d+\.\d+)"') { throw 'Could not read the version from AscendTraining.h.' }
$versionFile = Join-Path $folder 'Version.cs'
[IO.File]::WriteAllText($versionFile, "[assembly: System.Reflection.AssemblyVersion(`"$($Matches[1]).0`")]")
$sources += $versionFile

$tests = Join-Path $folder 'LauncherTests.exe'
& "$framework\csc.exe" @shared /target:exe /main:Ascend.Launcher.LauncherTests "/out:$tests" @sources (Join-Path $repo 'tests\LauncherTests.cs')
if ($LASTEXITCODE -ne 0) { throw 'The launcher tests did not compile.' }
& $tests (Join-Path $folder 'review')
if ($LASTEXITCODE -ne 0) { throw 'The launcher tests failed.' }
# The tests draw the exe's own icon, in the default Menu Color.
$icon = Join-Path $folder 'review\Ascend.ico'

& "$framework\csc.exe" @shared /target:winexe "/win32manifest:$(Join-Path $PSScriptRoot 'app.manifest')" "/win32icon:$icon" "/out:$Output" @sources
if ($LASTEXITCODE -ne 0) { throw 'The launcher did not compile. Quit it from the tray if it is running.' }
Write-Output "Built $Output"
