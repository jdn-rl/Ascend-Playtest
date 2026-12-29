param([string]$BakkesModFolder = (Join-Path $env:APPDATA 'bakkesmod\bakkesmod'))
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$workspace = Split-Path $repo -Parent
$dev = Join-Path $workspace 'build\shooting-accuracy-ui\ninja\AscendTraining.dll'
$share = Join-Path $workspace 'build\sharable\AscendTraining.dll'
$dest = Join-Path $BakkesModFolder 'plugins\AscendTraining.dll'

function Has-Marker([string]$path, [string]$marker) {
    return [IO.File]::Exists($path) -and [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($path)).Contains($marker)
}
if (-not (Has-Marker $dev 'BETTER_TRAINING_DEVELOPER_BUILD')) {
    throw 'The developer build is unavailable. This switcher requires the local developer edition.'
}
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
[Windows.Forms.Application]::EnableVisualStyles()
$form = New-Object Windows.Forms.Form
$form.Text = 'Ascend - Version Switcher'
$form.ClientSize = New-Object Drawing.Size(410, 200)
$form.StartPosition = 'CenterScreen'
$form.FormBorderStyle = 'FixedDialog'
$form.MaximizeBox = $false
$label = New-Object Windows.Forms.Label
$label.SetBounds(20, 18, 370, 48)
$form.Controls.Add($label)
$note = New-Object Windows.Forms.Label
$note.SetBounds(20, 132, 370, 55)
$note.Text = 'Close Rocket League before switching. Settings and personal bests are shared.'
$form.Controls.Add($note)
function Update-Status {
    $edition = if (Has-Marker $dest 'BETTER_TRAINING_DEVELOPER_BUILD') { 'Developer' }
        elseif (Has-Marker $dest 'BETTER_TRAINING_SHARABLE_BUILD') { 'Sharable' }
        elseif ([IO.File]::Exists($dest)) { 'Unknown or older build' } else { 'Not installed' }
    $label.Text = "Installed on disk: $edition`r`nChoose which version to load next time Rocket League starts."
}
function Set-Edition([string]$edition) {
    $stage = $null
    try {
        if (Get-Process RocketLeague -ErrorAction SilentlyContinue) { throw 'Close Rocket League completely before switching versions.' }
        $source = if ($edition -eq 'Developer') { $dev } else { $share }
        $marker = if ($edition -eq 'Developer') { 'BETTER_TRAINING_DEVELOPER_BUILD' } else { 'BETTER_TRAINING_SHARABLE_BUILD_NO_DEFENSE_GROUND_MATCH_DAILY_FLAG' }
        if (-not (Has-Marker $source $marker)) { throw "$edition build is missing or has the wrong edition marker. Rebuild it before switching." }
        if (-not [IO.Directory]::Exists((Join-Path $BakkesModFolder 'plugins'))) { throw 'BakkesMod plugins folder not found.' }
        $stage = Join-Path ([IO.Path]::GetTempPath()) ('better-training-switch-' + [guid]::NewGuid().ToString('N'))
        [IO.Directory]::CreateDirectory($stage) | Out-Null
        Copy-Item -LiteralPath $source -Destination (Join-Path $stage 'AscendTraining.dll')
        Copy-Item -LiteralPath (Join-Path $repo 'Install-Ascend.ps1') -Destination $stage
        Copy-Item -LiteralPath (Join-Path $repo 'assets') -Destination $stage -Recurse
        & (Join-Path $stage 'Install-Ascend.ps1') -BakkesModFolder $BakkesModFolder
        if ((Get-FileHash -LiteralPath $source).Hash -ne (Get-FileHash -LiteralPath $dest).Hash) { throw 'Installed DLL verification failed.' }
        Update-Status
        [Windows.Forms.MessageBox]::Show("$edition is installed. Start Rocket League to use it.", 'Ascend') | Out-Null
    } catch {
        [Windows.Forms.MessageBox]::Show($_.Exception.Message, 'Could not switch versions', 'OK', 'Error') | Out-Null
    } finally {
        if ($stage -and [IO.Directory]::Exists($stage)) { Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue }
    }
}
$devButton = New-Object Windows.Forms.Button
$devButton.Text = 'Use Developer'
$devButton.SetBounds(20, 76, 175, 40)
$devButton.Add_Click({ Set-Edition 'Developer' })
$form.Controls.Add($devButton)
$shareButton = New-Object Windows.Forms.Button
$shareButton.Text = 'Use Sharable'
$shareButton.SetBounds(215, 76, 175, 40)
$shareButton.Enabled = Has-Marker $share 'BETTER_TRAINING_SHARABLE_BUILD_NO_DEFENSE_GROUND_MATCH_DAILY_FLAG'
$shareButton.Add_Click({ Set-Edition 'Sharable' })
$form.Controls.Add($shareButton)
Update-Status
[void]$form.ShowDialog()
