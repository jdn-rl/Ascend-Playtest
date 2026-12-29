# Makes the key that signs Ascend's updates, once. The private half stays in your user folder and never goes in Git.
# Keep a backup of it: without this key no installed copy of Ascend will accept another update.
param([string]$KeyPath = (Join-Path $env:USERPROFILE '.ascend\update-key.xml'))
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $KeyPath) { throw "There is already a key at $KeyPath. Replacing it would lock out every installed copy." }
$folder = Split-Path $KeyPath -Parent
New-Item -ItemType Directory -Force $folder | Out-Null
# Only this Windows account may open the folder.
& icacls $folder /inheritance:r /grant:r "$($env:USERNAME):(OI)(CI)F" | Out-Null
if ($LASTEXITCODE -ne 0) { throw "Couldn't lock down $folder." }
$rsa = New-Object Security.Cryptography.RSACryptoServiceProvider 3072
try {
    $rsa.PersistKeyInCsp = $false
    [IO.File]::WriteAllText($KeyPath, $rsa.ToXmlString($true))
    Write-Output "Private key: $KeyPath"
    Write-Output 'Public key, for UpdateSource.Key in launcher\UpdateSource.cs:'
    Write-Output $rsa.ToXmlString($false)
} finally { $rsa.Dispose() }
