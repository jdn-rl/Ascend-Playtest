param(
    [Parameter(Mandatory=$true)][string]$DataFolder,
    [string]$SourceFolder,
    [string]$TrainingFolder,
    [switch]$ReuseInstalledCatalog
)
$ErrorActionPreference = 'Stop'
$revision = 'a2389caec0b875b756f99a9e2f018b723b416b5c'
$packs = @(
    @{Code='1A00-67BC-FB19-F107'; File='1614815980398-399BA5A544094D01C6F66C8157940186'; Hash='8dfafbba2a838a3e9b332e6cb4762f40fda1250cf8cb833c80eb79bc3c22b0d2'; Count=5},
    @{Code='54C3-691A-4F62-801F'; File='1610692206277-0013001300380002001501747654358E'; Hash='2377a3207f2e73e120c18f628f9a4460ded67867251a1598d42ae3d7e9a47872'; Count=18},
    @{Code='6CF3-4C0B-32B4-1AC7'; File='1609901900723-34C39E6E4757BC024533BCA077EB6666'; Hash='2108b9216ef16c31316fb9a8891aba48539648652b2ca7d349e32fd17c338b1a'; Count=9},
    @{Code='F9FD-082F-0764-D60D'; File='1656288583191-B9F7EEF54D35A05A8745AA9D12F1CE95'; Hash='0d0e348072797330634d7b6e70ef31adf0e9888d6d34d25d1873e030a0a340be'; Count=25},
    @{Code='852E-4860-1627-CC4A'; File='1656288506628-C3EE4DAB433501344C34619D6F5BC8BC'; Hash='69c3d38cdb83e3c874a5796f31e10fb6c6d68a0d3a4e6be0c3b8eec4c47e61e0'; Count=25},
    @{Code='0D9C-60FB-5E12-1D4D'; File='1656288508339-2C1A40ED40E0D116899F69AF1C2A47F2'; Hash='214aa1338722b64b385196b5e0bc42377fc79bd0529564cbf86bb0f4454ee42b'; Count=15},
    @{Code='A038-0E19-37E0-D8BB'; File='1615308531439-4FBB34C640E432A322056B8619404D24'; Hash='d5df28b54332f1b3f8d83d130aef4b6e8356d0e64b6b7c11283fa89f6f3c9394'; Count=12},
    @{Code='A602-960D-CAD7-B3E2'; File='1623877279719-579D492B46247A54ED9B8A9E3F38B20B'; Hash='74c357a8642beb012b65586107cfb15fbe6c944b1f9e87d04d067eff3ed47687'; Count=33},
    @{Code='C7E0-9E0B-B739-A899'; File='1610692352583-3EABEE904967B9C05D8010970937579B'; Hash='b84f50fcde93ec5f1491a3ea46d8bf7f0f0c79ad29abe883ef754e327b11725d'; Count=48},
    @{Code='2025-9644-D481-EE5D'; File='1656299460058-530977AA40ED8725126CF89C63FDB47C'; Hash='379f266a888f6e5726ae4af73e45d203ce92ed08029b1b0668b3803dfdfee6a4'; Count=24},
    @{Code='89A8-606C-B866-EF30'; File='1628307385785-2BACB4C744081E571E1460991EAF8B8D'; Hash='956b12c8a4866bd7670df078a9909691fa6b86427eecbfbe00278a646942f125'; Count=15},
    @{Code='D8AE-F9F3-687C-C465'; File='1656288619484-F4D7E4D24E24B36A96D98CBD58850FB4'; Hash='8add69ab5e899e9b95fe1defc89688848ba2637ec2900160bc889caaa7241f55'; Count=50},
    @{Code='6273-1A94-39BE-B1C4'; File='369A31B843B3387D8ACB2FB01EF042AC'; Hash='ff55b6f82882b7e343b848992ee8dc8c8e42994664bf2045075062a7bfde1c80'; Count=50; Local=$true},
    @{Code='D7F8-FD53-98D1-DAFE'; File='1610692418372-A734748745B898A3A1F8ADB10B7807C7'; Hash='ef3453cfbb44d9492fe58a2402926cf7b0e47f0fd73dcf131f42ae8f34a60aa5'; Count=40},
    @{Code='B4EB-C56A-BA9D-5300'; File='1610692376969-52613A914A20E5485961709EBC0216A4'; Hash='621fba497f9f047c31fcc2ca714bfd34d3ca8dc2e7dc8ff5c4d81e40c16d45ce'; Count=24},
    @{Code='4F90-42DF-20E4-21F4'; File='1614192598692-C64756C94AA3D08B86A762BD1FCB659D'; Hash='f384f75545314e0d54ae82e8f61873d58c71cae02954098dddb33f3b5e4bb798'; Count=15},
    @{Code='8D93-C997-0ACD-8416'; File='1610692374560-50574016477F280F2CA71489F634E022'; Hash='c3a77516172d43001bddea3a7f6a1c8ec01f94caad9eb5b6ec25ed5f67946fa1'; Count=40},
    @{Code='6EB1-79B2-33B8-681C'; File='1609638263779-866144DA465B79A4906A7CB0C27C8700'; Hash='bf4c77d69967bc3aa11b53353431ba0d5aaacaa2d250cc4fbde3a06e41bbe8fa'; Count=50},
    @{Code='92A3-ACDF-2752-DFDB'; File='1656288617549-F3A92BFA4602C0E20C7340B5D57A50DA'; Hash='6106f5e9ef270340e6caf6b8e62a61fa43f4496a6dde207c3d1185cec32b6386'; Count=20},
    @{Code='9A02-8D65-4923-0A11'; File='1610692309061-001500080018000C000D018D6206178F'; Hash='95a1832c99f30f303842aeed44307048e32555ce32e5f41ba05291e6ed03df92'; Count=20}
)
# The trial order is shared by every installation so slot numbers identify a shot.
$lineups = @(
    @(
        '1A00-67BC-FB19-F107/5', '1A00-67BC-FB19-F107/3', '54C3-691A-4F62-801F/9', '6CF3-4C0B-32B4-1AC7/1', 'F9FD-082F-0764-D60D/17',
        'F9FD-082F-0764-D60D/16', 'F9FD-082F-0764-D60D/8', '852E-4860-1627-CC4A/20', '0D9C-60FB-5E12-1D4D/1', 'F9FD-082F-0764-D60D/4',
        '852E-4860-1627-CC4A/2', 'A038-0E19-37E0-D8BB/4', 'F9FD-082F-0764-D60D/10', '852E-4860-1627-CC4A/23', '852E-4860-1627-CC4A/3',
        'A602-960D-CAD7-B3E2/1', 'A602-960D-CAD7-B3E2/3', 'A602-960D-CAD7-B3E2/12', 'A602-960D-CAD7-B3E2/23', 'F9FD-082F-0764-D60D/1',
        'F9FD-082F-0764-D60D/5', 'F9FD-082F-0764-D60D/6', 'F9FD-082F-0764-D60D/14', 'F9FD-082F-0764-D60D/23', '852E-4860-1627-CC4A/1',
        '54C3-691A-4F62-801F/3', '0D9C-60FB-5E12-1D4D/12', '6CF3-4C0B-32B4-1AC7/2', '6CF3-4C0B-32B4-1AC7/3', 'A602-960D-CAD7-B3E2/7'
    ),
    @(
        '2025-9644-D481-EE5D/21', '89A8-606C-B866-EF30/14', '89A8-606C-B866-EF30/15', 'D8AE-F9F3-687C-C465/36', 'D8AE-F9F3-687C-C465/17',
        'D8AE-F9F3-687C-C465/41', '6273-1A94-39BE-B1C4/12', '2025-9644-D481-EE5D/16', '6CF3-4C0B-32B4-1AC7/2', 'D7F8-FD53-98D1-DAFE/6',
        '2025-9644-D481-EE5D/13', 'D7F8-FD53-98D1-DAFE/8', '6CF3-4C0B-32B4-1AC7/3', 'D7F8-FD53-98D1-DAFE/39', 'D7F8-FD53-98D1-DAFE/21',
        'D7F8-FD53-98D1-DAFE/11', 'C7E0-9E0B-B739-A899/1', 'C7E0-9E0B-B739-A899/8', 'C7E0-9E0B-B739-A899/11', 'C7E0-9E0B-B739-A899/25',
        'D7F8-FD53-98D1-DAFE/32', 'B4EB-C56A-BA9D-5300/3', '6273-1A94-39BE-B1C4/11', 'F9FD-082F-0764-D60D/1', 'F9FD-082F-0764-D60D/5',
        'F9FD-082F-0764-D60D/4', '852E-4860-1627-CC4A/20', 'A602-960D-CAD7-B3E2/27', 'A602-960D-CAD7-B3E2/23', 'F9FD-082F-0764-D60D/16',
        '852E-4860-1627-CC4A/2', 'F9FD-082F-0764-D60D/12', 'F9FD-082F-0764-D60D/17', 'A602-960D-CAD7-B3E2/12', '6CF3-4C0B-32B4-1AC7/1',
        '89A8-606C-B866-EF30/13', 'D7F8-FD53-98D1-DAFE/22', 'A038-0E19-37E0-D8BB/4', '6EB1-79B2-33B8-681C/11', '852E-4860-1627-CC4A/23',
        '6273-1A94-39BE-B1C4/3', '6273-1A94-39BE-B1C4/13', '6273-1A94-39BE-B1C4/15', '6273-1A94-39BE-B1C4/36', '6273-1A94-39BE-B1C4/37',
        '6273-1A94-39BE-B1C4/38', '6273-1A94-39BE-B1C4/45', '6273-1A94-39BE-B1C4/46', '6273-1A94-39BE-B1C4/47', '6273-1A94-39BE-B1C4/49',
        'D7F8-FD53-98D1-DAFE/3', 'D7F8-FD53-98D1-DAFE/13', 'D7F8-FD53-98D1-DAFE/15', 'D7F8-FD53-98D1-DAFE/19', 'D7F8-FD53-98D1-DAFE/23',
        'D7F8-FD53-98D1-DAFE/35'
    ),
    @(
        '4F90-42DF-20E4-21F4/7', 'D8AE-F9F3-687C-C465/6', 'D8AE-F9F3-687C-C465/37', 'B4EB-C56A-BA9D-5300/8', '4F90-42DF-20E4-21F4/12',
        'B4EB-C56A-BA9D-5300/18', '6273-1A94-39BE-B1C4/43', '6273-1A94-39BE-B1C4/47', 'D7F8-FD53-98D1-DAFE/4', '89A8-606C-B866-EF30/6',
        'D7F8-FD53-98D1-DAFE/22', '89A8-606C-B866-EF30/7', '8D93-C997-0ACD-8416/6', '6273-1A94-39BE-B1C4/38', 'D7F8-FD53-98D1-DAFE/33',
        'C7E0-9E0B-B739-A899/9', 'C7E0-9E0B-B739-A899/10', '4F90-42DF-20E4-21F4/1', '4F90-42DF-20E4-21F4/14', '8D93-C997-0ACD-8416/4',
        '8D93-C997-0ACD-8416/13', '8D93-C997-0ACD-8416/23', 'C7E0-9E0B-B739-A899/1', 'C7E0-9E0B-B739-A899/8', 'B4EB-C56A-BA9D-5300/16',
        '4F90-42DF-20E4-21F4/2', '6273-1A94-39BE-B1C4/8', '6273-1A94-39BE-B1C4/9', '89A8-606C-B866-EF30/8', '4F90-42DF-20E4-21F4/8',
        '92A3-ACDF-2752-DFDB/7', 'D8AE-F9F3-687C-C465/5', 'D8AE-F9F3-687C-C465/31', '9A02-8D65-4923-0A11/16', 'D8AE-F9F3-687C-C465/36',
        '6273-1A94-39BE-B1C4/49', 'B4EB-C56A-BA9D-5300/17', '92A3-ACDF-2752-DFDB/8', 'D8AE-F9F3-687C-C465/17', 'F9FD-082F-0764-D60D/25',
        '6273-1A94-39BE-B1C4/4', '6273-1A94-39BE-B1C4/7', '6273-1A94-39BE-B1C4/10', '6273-1A94-39BE-B1C4/17', '6273-1A94-39BE-B1C4/19',
        '6273-1A94-39BE-B1C4/27', '6273-1A94-39BE-B1C4/29', '6273-1A94-39BE-B1C4/40', '6273-1A94-39BE-B1C4/41', '6273-1A94-39BE-B1C4/42',
        'D7F8-FD53-98D1-DAFE/1', 'D7F8-FD53-98D1-DAFE/2', 'D7F8-FD53-98D1-DAFE/5', 'D7F8-FD53-98D1-DAFE/7', 'D7F8-FD53-98D1-DAFE/31',
        'D7F8-FD53-98D1-DAFE/37'
    )
)

# Changes requested from playtesting, keyed by tier and source round.
# Tier numbering matches the zero-based lineup indexes.
$adjustments = @{
    '1/D8AE-F9F3-687C-C465/17' = @{SpeedScale = 0.75; ForwardOffset = 0}
    '2/B4EB-C56A-BA9D-5300/16' = @{SpeedScale = 1; ForwardOffset = 2100}
}

$keyHex = 'D78C324A9442943C6D65CE9881854C416899220CC7A14640939B963C932A6FAF'
[byte[]]$key = for ($i=0; $i -lt $keyHex.Length; $i+=2) { [Convert]::ToByte($keyHex.Substring($i,2),16) }

function Read-TrainingPayload([byte[]]$Bytes) {
    if ($Bytes.Length -lt 24 -or ($Bytes.Length - 8) % 16 -ne 0 -or
        [BitConverter]::ToUInt32($Bytes, 0) -ne ($Bytes.Length - 8)) {
        throw 'Invalid training file envelope'
    }
    $aes = [Security.Cryptography.Aes]::Create()
    try {
        $aes.Key = $key
        $aes.Mode = 'ECB'
        $aes.Padding = 'None'
        $decoder = $aes.CreateDecryptor()
        try { return ,$decoder.TransformFinalBlock($Bytes, 8, $Bytes.Length - 8) }
        finally { $decoder.Dispose() }
    } finally { $aes.Dispose() }
}

function Read-ShotRows([byte[]]$Raw) {
    # Match the two archetypes inside one authored round. Pairing independent
    # lists can silently shift every following shot if a round is malformed.
    $text = [Text.Encoding]::ASCII.GetString($Raw)
    foreach ($round in ($text -split 'SerializedArchetypes' | Select-Object -Skip 1)) {
        $normalized = $round.Replace([string][char]0, '')
        $objects = @(foreach ($match in [regex]::Matches($normalized,'\{"[^{}]*\}')) {
            ConvertFrom-Json -InputObject $match.Value
        })
        $balls = @($objects | Where-Object ObjectArchetype -eq 'Archetypes.Ball.Ball_GameEditor')
        $cars = @($objects | Where-Object ObjectArchetype -eq 'Archetypes.GameEditor.DynamicSpawnPointMesh')
        if ($balls.Count -ne 1 -or $cars.Count -ne 1) { throw 'Expected one car and one ball in this round.' }
        $c = $cars[0]
        $b = $balls[0]
        $fields = @($c.LocationX,$c.LocationY,$c.LocationZ,$c.RotationP,$c.RotationY,$c.RotationR,
                    $b.StartLocationX,$b.StartLocationY,$b.StartLocationZ,$b.VelocityStartRotationP,$b.VelocityStartRotationY,$b.VelocityStartSpeed)
        if ($fields.Count -ne 12 -or ($fields -contains $null)) { throw 'Missing authored shot field.' }
        $valid = $null -ne $c.LocationX -and $null -ne $b.StartLocationX -and
            [Math]::Abs($c.LocationX) -le 4100 -and [Math]::Abs($b.StartLocationX) -le 4100 -and
            [Math]::Abs($c.LocationY) -le 5900 -and [Math]::Abs($b.StartLocationY) -le 5900 -and
            $c.LocationZ -ge 0 -and $c.LocationZ -le 2044 -and
            $b.StartLocationZ -ge 0 -and $b.StartLocationZ -le 2044 -and
            $b.VelocityStartSpeed -ge 0 -and $b.VelocityStartSpeed -le 6000
        [pscustomobject]@{Valid=$valid; Row=(($fields | ForEach-Object {
            ([double]$_).ToString('R',[Globalization.CultureInfo]::InvariantCulture)
        }) -join ' ')}
    }
}


function Test-InstalledCatalog([string]$Path) {
    if (-not [IO.File]::Exists($Path) -or (Get-Item -LiteralPath $Path).Length -gt 65536) { return $false }
    $rows = [IO.File]::ReadAllLines($Path)
    $expectedCount = $lineups.Count
    foreach ($lineup in $lineups) { $expectedCount += $lineup.Count }
    if ($rows.Count -ne $expectedCount) { return $false }
    $index = 0
    $number = '[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?'
    foreach ($lineup in $lineups) {
        if ($rows[$index++] -cne [string]$lineup.Count) { return $false }
        foreach ($round in $lineup) {
            $tail = [regex]::Escape($round.Replace('/', ' '))
            if ($rows[$index++] -cnotmatch "^(?:$number ){12}$tail$") { return $false }
        }
    }
    return $true
}

[IO.Directory]::CreateDirectory($DataFolder) | Out-Null
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$catalogPath = Join-Path $DataFolder 'AscendTraining-packs-066.txt'
if ($ReuseInstalledCatalog -and -not $SourceFolder -and (Test-InstalledCatalog $catalogPath)) {
    Write-Host 'Using the installed shot catalog.'
} else {
    if (-not $TrainingFolder) {
        $documents = [Environment]::GetFolderPath('MyDocuments')
        if ($documents) { $TrainingFolder = Join-Path $documents 'My Games\Rocket League\TAGame\Training' }
    }
    $sourceRows = @{}
    $web = New-Object Net.WebClient
    try {
        foreach ($pack in $packs) {
            $file = $pack.File + '.Tem'
            if ($pack.Local) {
                $local = Join-Path $PSScriptRoot $file
                if (-not (Test-Path -LiteralPath $local -PathType Leaf) -and $TrainingFolder) {
                    $match = Get-ChildItem -LiteralPath $TrainingFolder -Recurse -File -Filter $file -ErrorAction SilentlyContinue |
                        Select-Object -First 1
                    if ($match) { $local = $match.FullName }
                }
                if (-not (Test-Path -LiteralPath $local -PathType Leaf)) {
                    throw "Copy the LJ Shooting Needs Help file $file next to Install.cmd and run it again."
                }
                $bytes = [IO.File]::ReadAllBytes($local)
            }
            elseif ($SourceFolder) { $bytes = [IO.File]::ReadAllBytes((Join-Path $SourceFolder $file)) }
            else { $bytes = $web.DownloadData("https://raw.githubusercontent.com/daftpenguin/trainingpacks/$revision/Tem/$file") }
            $sha = [Security.Cryptography.SHA256]::Create()
            try { $hash = [BitConverter]::ToString($sha.ComputeHash($bytes)).Replace('-','') }
            finally { $sha.Dispose() }
            if ($hash -ne $pack.Hash) { throw "Unexpected pack contents for $file" }
            $rows = @(Read-ShotRows (Read-TrainingPayload $bytes))
            if ($rows.Count -ne $pack.Count) { throw "Unexpected number of shots in $file" }
            $sourceRows[$pack.Code] = $rows
        }
    } finally { $web.Dispose() }

    $lines = New-Object 'System.Collections.Generic.List[string]'
    $names = @('Beginner', 'Intermediate', 'Advanced')
    for ($tier = 0; $tier -lt $lineups.Count; $tier++) {
        $order = $lineups[$tier]
        $expectedCount = if ($tier -eq 0) { 30 } else { 56 }
        if ($order.Count -ne $expectedCount -or @($order | Select-Object -Unique).Count -ne $expectedCount) { throw "Invalid trial lineup." }
        $lines.Add([string]$order.Count)
        foreach ($slot in $order) {
            $code, $round = $slot.Split('/')
            $row = $sourceRows[$code][[int]$round-1]
            if (-not $row.Valid) { throw "Invalid curated round $slot" }
            $data = $row.Row
            if ($change = $adjustments["$tier/$slot"]) {
                $culture = [Globalization.CultureInfo]::InvariantCulture
                $fields = $data.Split(' ')
                $fields[1] = ([double]::Parse($fields[1], $culture) + $change.ForwardOffset).ToString('R', $culture)
                $fields[7] = ([double]::Parse($fields[7], $culture) + $change.ForwardOffset).ToString('R', $culture)
                $fields[11] = ([double]::Parse($fields[11], $culture) * $change.SpeedScale).ToString('R', $culture)
                $data = $fields -join ' '
            }
            $lines.Add("$data $code $round")
        }
        Write-Host "$($names[$tier]): $($order.Count) shots"
    }

    $temp = Join-Path $DataFolder ([IO.Path]::GetRandomFileName())
    try {
        [IO.File]::WriteAllLines($temp,$lines,[Text.Encoding]::ASCII)
        if ([IO.File]::Exists($catalogPath)) {
            [IO.File]::Replace($temp,$catalogPath,($temp + '.bak'))
            [IO.File]::Delete(($temp + '.bak'))
        } else {
            [IO.File]::Move($temp,$catalogPath)
        }
    } finally {
        if ([IO.File]::Exists($temp)) { [IO.File]::Delete($temp) }
    }
}

# Cache original Rocket League glyphs as tintable masks.
function Install-MenuGlyph($name, $sourceName, $url, $expectedHash) {
    $destination = Join-Path $DataFolder $name
    if ([IO.File]::Exists($destination)) { return }
    $sourceIcon = Join-Path $PSScriptRoot $sourceName
    $download = Join-Path $DataFolder ([IO.Path]::GetRandomFileName())
    $renderMask = Join-Path $DataFolder ([IO.Path]::GetRandomFileName())
    try {
        if (-not [IO.File]::Exists($sourceIcon)) {
            Invoke-WebRequest -Uri $url -UseBasicParsing -TimeoutSec 12 -OutFile $download
            $sourceIcon = $download
        }
        $hash = (Get-FileHash -LiteralPath $sourceIcon -Algorithm SHA256).Hash
        if ($hash -ne $expectedHash) {
            throw 'Unexpected icon file contents.'
        }
        Add-Type -AssemblyName System.Drawing
        $source = [Drawing.Bitmap]::new($sourceIcon)
        try {
            $mask = [Drawing.Bitmap]::new($source.Width, $source.Height, [Drawing.Imaging.PixelFormat]::Format32bppArgb)
            try {
                for ($y = 0; $y -lt $source.Height; $y++) {
                    for ($x = 0; $x -lt $source.Width; $x++) {
                        $alpha = $source.GetPixel($x, $y).A
                        $mask.SetPixel($x, $y, [Drawing.Color]::FromArgb($alpha, 255, 255, 255))
                    }
                }
                $mask.Save($renderMask, [Drawing.Imaging.ImageFormat]::Png)
            } finally { $mask.Dispose() }
        } finally { $source.Dispose() }
        [IO.File]::Move($renderMask, $destination)
    } catch {
        Write-Warning "Icon setup failed for $name. Ascend will still install. $_"
    } finally {
        [IO.File]::Delete($download)
        [IO.File]::Delete($renderMask)
    }
}

if (-not $SourceFolder) {
    Install-MenuGlyph 'PowerShotsStriker.png' 'Striker_training_icon.png' `
        'https://static.wikia.nocookie.net/rocketleague/images/9/9d/Striker_training_icon.png/revision/latest?format=original' `
        'c3f72f67230a07ecbd9bcebdfabd4d3692257e13bf92749a2398cc05538f45e9'
    Install-MenuGlyph 'BetterTrainingCap.png' 'Tutorial_training_icon.png' `
        'https://static.wikia.nocookie.net/rocketleague/images/0/03/Tutorial_training_icon.png/revision/latest?format=original' `
        '3a404b9e0821d07744974c912b583f25b61ccd823bc6d3fa94ea3dd81dc024f8'
    Install-MenuGlyph 'BetterTrainingCustomTraining.png' 'Custom-training-icon.png' `
        'https://static.wikia.nocookie.net/rocketleague/images/a/a7/Custom-training-icon.png/revision/latest?format=original' `
        'c099127de048beec66f042fda66bf0e0b9db4e9dcd6a36345415c8697ed67604'

    # Every skill tier's emblem, saved as Champion2.png and so on.
    $ranks = [ordered]@{
        'Bronze1' = '13069B2F0915BD1E794B43B44C67BA8EAF9DC6CF0A8C30A24E5DF775D41CB889'
        'Bronze2' = 'F734B2BC604712DD8DA6D1982A2497E388DEA8AC408CECA86887210768D2BC44'
        'Bronze3' = '295A8BA8B82D605739614493D5149EDE12487A57ECE8DC7C3598E9B0F4FB67D4'
        'Silver1' = '731B7C31A867C98A23C17F8D4BEE6450774C1EEAB225BD6F6594A4A33353C082'
        'Silver2' = 'E8203452D35AE62AC4859B9922C6CDCE5618BAE7BF6943CB5EE505C08C736885'
        'Silver3' = '3485A8106A45704C59BBBA02315D0DC141401317738BD9FD33C25602FF7AFC21'
        'Gold1' = '33E610062324D4C590D0BE5430E6C4558C18DAAE39CDF4676DB8E171F37C39CA'
        'Gold2' = 'ACD61BB3A152FF20102887E407FC510E1A125BAF11B8F3F5B90945EDE992D0C4'
        'Gold3' = '4721086DDF2265F884BE3A10C36D2330C8FEA1622E668091C5752230BAEB5BEA'
        'Platinum1' = '38F82EF82382CFCA7B2F099364559F66C017924FE6355BA80D24C7B1DBE48C3E'
        'Platinum2' = 'D82E967220FDF90964B11F8A97AD226E66EC3E1EF20A42CDEAE5B6F11D673E74'
        'Platinum3' = '567A34A852E63EF0E26D20F91E28B54F295AF2F9D2C13849C35CBDF2F102EC21'
        'Diamond1' = '00BBAE740CE4E977F80DA4511A4ED6ED4CE5A64EC3FE1C372DD8C12AB0D6C8EA'
        'Diamond2' = '8A3F256EC204E54DF9E9B1E98DC5CD5BEF7C5BC67074A94B116175BB05C9BF7C'
        'Diamond3' = '403042618B509A3B2A75D63F805167F57B8A2355B86DC421F389D6979D4D5961'
        'Champion1' = '55CB853A72CA608B0366874C3F35CB5BFAF099B60A788BA3887A12B9EFC476AC'
        'Champion2' = '890A7F59AC0731812DCA4D664C42993BCDFBD399B1068F54E2B00ADD83FF3721'
        'Champion3' = '2DC1B81DE0E6C2061EC5118DADD38CCEB290CD2770A8D94B52F50EAEA927F6DC'
        'Grandchampion1' = '8C75713FB9F5F0728E341DD4CE403DA667ED627BB525674998BCFBD6D40B7DBC'
        'Grandchampion2' = '9F6F63094B5D7E172A1EFE2EB4439E4FCF6F892D59E566290ADB7DC7CE3187F5'
        'Grandchampion3' = '5ED55E3005C0DBE98FDF7F7740DD63C724829185D962A719DDC7A1A0FC576438'
        'SupersonicLegend' = 'FF6A5C64D7F043C4E78F9457CC703A3DDF527A6F49D64239E9537B850CBC59B7'
    }
    $rankFolder = (New-Item -ItemType Directory -Force -Path (Join-Path $DataFolder 'BetterTrainingRanks')).FullName
    foreach ($rank in $ranks.Keys) {
        $destination = Join-Path $rankFolder ($rank + '.png')
        if ([IO.File]::Exists($destination)) { continue }
        $name = ($rank -replace '^Grandchampion', 'Grand_champion' -replace '^Supersonic', 'Supersonic_') + '_rank_icon.png'
        $md5 = [Security.Cryptography.MD5]::Create()
        try { $key = [BitConverter]::ToString($md5.ComputeHash([Text.Encoding]::UTF8.GetBytes($name))).Replace('-', '').ToLowerInvariant() }
        finally { $md5.Dispose() }
        $url = "https://static.wikia.nocookie.net/rocketleague/images/$($key.Substring(0,1))/$($key.Substring(0,2))/$name/revision/latest?format=original"
        $download = Join-Path $rankFolder ([IO.Path]::GetRandomFileName())
        try {
            Invoke-WebRequest -Uri $url -UseBasicParsing -TimeoutSec 12 -OutFile $download
            if ((Get-FileHash -LiteralPath $download).Hash -ne $ranks[$rank]) { throw 'Unexpected rank icon contents.' }
            [IO.File]::Move($download, $destination)
        } catch {
            Write-Warning "Could not install the $rank emblem. The menu can display the rank name. $_"
        } finally {
            [IO.File]::Delete($download)
        }
    }
}
