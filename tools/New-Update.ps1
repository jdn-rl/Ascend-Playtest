# Signs a Setup.exe as an update and puts both files to publish in one folder. It uploads nothing.
param(
    [Parameter(Mandatory)][string]$SetupExe,
    [string]$Notes = '',
    # What the installer is called on the download page. By default it carries the version.
    [string]$Name,
    [string]$OutputDirectory = (Join-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) 'build\update'),
    [string]$KeyPath = (Join-Path $env:USERPROFILE '.ascend\update-key.xml')
)
$ErrorActionPreference = 'Stop'
if (-not (Test-Path -LiteralPath $KeyPath)) { throw "No signing key at $KeyPath. Restore your backup, or run tools\New-UpdateKey.ps1 if none was ever made." }
$setup = Get-Item -LiteralPath $SetupExe
$version = [version]$setup.VersionInfo.FileVersion
if ($Notes -match "[`r`n]") { throw 'Keep the notes on one line.' }
$rsa = New-Object Security.Cryptography.RSACryptoServiceProvider
$sha = New-Object Security.Cryptography.SHA256CryptoServiceProvider
try {
    $rsa.PersistKeyInCsp = $false
    $rsa.FromXmlString([IO.File]::ReadAllText($KeyPath))
    # A copy of Ascend only accepts the key it was built with, so a mismatch here would publish an update nobody can install.
    $source = [IO.File]::ReadAllText((Join-Path (Split-Path $PSScriptRoot -Parent) 'launcher\UpdateSource.cs'))
    if (-not $source.Contains($rsa.ToXmlString($false))) { throw "The key at $KeyPath isn't the one in launcher\UpdateSource.cs." }
    if (-not $Name) { $Name = "Ascend-$($version.ToString(3))-Setup.exe" }
    $lines = 'Ascend update 1', "version=$($version.ToString(3))", "file=$name", "size=$($setup.Length)",
        "sha256=$((Get-FileHash -LiteralPath $setup.FullName -Algorithm SHA256).Hash.ToLowerInvariant())", "notes=$Notes"
    $signed = ($lines -join "`n") + "`n"
    $utf8 = New-Object Text.UTF8Encoding $false
    $signature = [Convert]::ToBase64String($rsa.SignData($utf8.GetBytes($signed), $sha))
    New-Item -ItemType Directory -Force $OutputDirectory | Out-Null
    Copy-Item -LiteralPath $setup.FullName -Destination (Join-Path $OutputDirectory $name) -Force
    [IO.File]::WriteAllText((Join-Path $OutputDirectory 'update.txt'), $signed + "signature=$signature`n", $utf8)
    Write-Output "Signed $name. Publish both files in $OutputDirectory together."
} finally { $rsa.Dispose(); $sha.Dispose() }
