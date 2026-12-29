# Fetches ONNX Runtime for the SSL bot (src/QuestionBot.h). The DLL is a compiled binary, so Git does not keep it.
$ErrorActionPreference = 'Stop'
$version = '1.32.0'
$zipHash = 'AAA1D04FCF86BD31E84B90BC0CBDE80E632BD0720DCC5D8BA05C4FE45C09D127'
$dllHash = '348C3D29D6995EEE37E3451825EADDB7EA7400BE3AFDA6CA2286B12BC775F042'
$destination = Join-Path (Split-Path $PSScriptRoot -Parent) 'assets\bots\question\onnxruntime.dll'
if ([IO.File]::Exists($destination) -and (Get-FileHash -LiteralPath $destination).Hash -eq $dllHash) {
    Write-Host "ONNX Runtime $version is already there."
    return
}
$name = "onnxruntime-win-x64-$version"
$work = Join-Path ([IO.Path]::GetTempPath()) ('ascend-onnxruntime-' + [guid]::NewGuid().ToString('N'))
[IO.Directory]::CreateDirectory($work) | Out-Null
try {
    $zip = Join-Path $work "$name.zip"
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    $ProgressPreference = 'SilentlyContinue'
    Invoke-WebRequest -UseBasicParsing -OutFile $zip `
        -Uri "https://github.com/microsoft/onnxruntime/releases/download/v$version/$name.zip"
    if ((Get-FileHash -LiteralPath $zip).Hash -ne $zipHash) { throw 'The download does not match its published hash.' }
    Expand-Archive -LiteralPath $zip -DestinationPath (Join-Path $work 'files')
    $dll = Join-Path $work "files\$name\lib\onnxruntime.dll"
    if ((Get-FileHash -LiteralPath $dll).Hash -ne $dllHash) { throw 'onnxruntime.dll does not match its expected hash.' }
    Copy-Item -LiteralPath $dll -Destination $destination -Force
    Write-Host "ONNX Runtime $version is in $destination"
} finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}
