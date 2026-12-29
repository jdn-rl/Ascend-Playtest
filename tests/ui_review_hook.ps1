param(
    [ValidateSet('post', 'stop')]
    [string]$Mode = 'stop'
)

$ErrorActionPreference = 'SilentlyContinue'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$markerDir = Join-Path $root 'build\ui-review'
$marker = Join-Path $markerDir '.ui_touched'
$payload = [Console]::In.ReadToEnd()

if ($Mode -eq 'post') {
    if ($payload -match 'TrainingWindow\.cpp|src[\\/]+window[\\/]|GoalOverlay\.cpp|MenuNavigation\.h|Palette\.h') {
        New-Item -ItemType Directory -Force -Path $markerDir | Out-Null
        Set-Content -LiteralPath $marker -Value (Get-Date).ToString('o') -Encoding UTF8
    }
    exit 0
}

if (-not (Test-Path -LiteralPath $marker)) {
    exit 0
}

$buildDir = Join-Path $root 'build\shooting-accuracy-ui\ninja'
$exe = Join-Path $buildDir 'ui_review_check.exe'
$vcvars = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat'

if (-not (Test-Path -LiteralPath $vcvars)) {
    exit 0
}

$cmd = "`"$vcvars`" && cmake --build `"$buildDir`" --target ui_review_check && `"$exe`" `"$markerDir`""
$output = cmd /c $cmd 2>&1 | Out-String
$passed = ($LASTEXITCODE -eq 0)

Remove-Item -LiteralPath $marker -Force -ErrorAction SilentlyContinue

$note = if ($passed) {
    'In-game UI auto-review PASSED (ui_review_check). Rendered PNGs in build/ui-review/ (01_home.png..12_flag_modal.png). Visually inspect modified screens and verify Impeccable craft-floor criteria (contrast, hierarchy, zero clipping/clutter, sticky header, Summary half-width/same-height) before concluding.'
} else {
    "In-game UI auto-review FAILED (ui_review_check):`n$output`nFix the build or UI layout assertions before concluding."
}

$json = @{
    systemMessage = $note
    additionalContext = $note
} | ConvertTo-Json -Compress

Write-Output $json
exit 0
