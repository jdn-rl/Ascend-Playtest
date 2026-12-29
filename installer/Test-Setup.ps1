# Compiles Setup with a small pretend payload and launcher, then installs, updates and uninstalls in a temporary folder.
param(
    [string]$Folder = (Join-Path $PSScriptRoot '..\..\build\setup-tests'),
    [switch]$Playtest
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$Folder = [IO.Path]::GetFullPath($Folder)
if (Test-Path -LiteralPath $Folder) { Remove-Item -LiteralPath $Folder -Recurse -Force }
$payload = Join-Path $Folder 'payload\Ascend'
New-Item -ItemType Directory -Force (Join-Path $payload 'assets\Sensei') | Out-Null
if ([IO.File]::ReadAllText((Join-Path $PSScriptRoot 'SetupInstaller.cs')) -notmatch 'ProductVersion\s*=\s*"([^"]+)"') { throw 'No version in SetupInstaller.cs.' }
$ascii = [Text.Encoding]::ASCII
$edition = if ($Playtest) { 'BETTER_TRAINING_SHARABLE_BUILD_NO_DEFENSE_GROUND_MATCH_DAILY_FLAG_PLAYTEST' } else { 'plugin' }
[IO.File]::WriteAllBytes((Join-Path $payload 'AscendTraining.dll'), $ascii.GetBytes("$edition$($Matches[1])`0"))
[IO.File]::WriteAllText((Join-Path $payload 'assets\Ascend.png'), 'logo')
[IO.File]::WriteAllText((Join-Path $payload 'assets\Sensei\Sensei.png'), 'sensei')
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = Join-Path $Folder 'payload.zip'
[IO.Compression.ZipFile]::CreateFromDirectory((Join-Path $Folder 'payload'), $zip)

$framework = 'C:\Windows\Microsoft.NET\Framework64\v4.0.30319'
# Writes down what Setup asked for and answers with the number in answer.txt.
$stub = Join-Path $Folder 'StubLauncher.cs'
[IO.File]::WriteAllText($stub, @'
using System; using System.IO;
class Stub { static int Main(string[] args) {
    string here = AppDomain.CurrentDomain.BaseDirectory, answer = Path.Combine(here, "..\\answer.txt");
    File.AppendAllText(Path.Combine(here, "..\\asked.txt"), string.Join(" ", args) + "\n");
    return File.Exists(answer) ? int.Parse(File.ReadAllText(answer)) : 0; } }
'@)
$stubExe = Join-Path $Folder 'StubLauncher.exe'
& "$framework\csc.exe" /nologo /target:winexe "/out:$stubExe" $stub
if ($LASTEXITCODE -ne 0) { throw 'The pretend launcher did not compile.' }
$tests = Join-Path $Folder 'SetupTests.exe'
$cscArgs = @('/nologo', '/platform:x64', '/warnaserror+', '/target:exe', '/main:AscendSetup.SetupTests', "/out:$tests",
    "/resource:$zip,Ascend.Payload.zip", "/resource:$stubExe,Ascend.Launcher.exe", "/resource:$(Join-Path $repo 'assets\Ascend.png'),Ascend.Logo.png",
    "/reference:$framework\System.IO.Compression.dll", "/reference:$framework\System.IO.Compression.FileSystem.dll",
    (Join-Path $PSScriptRoot 'SetupInstaller.cs'), (Join-Path $repo 'tests\SetupTests.cs'))
if ($Playtest) { $cscArgs = @('-define:PLAYTEST') + $cscArgs }
& "$framework\csc.exe" @cscArgs
if ($LASTEXITCODE -ne 0) { throw 'The Setup tests did not compile.' }
& $tests $Folder
if ($LASTEXITCODE -ne 0) { throw 'The Setup tests failed.' }
