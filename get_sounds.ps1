# Downloads the free Kenney "Interface Sounds" pack (CC0 / public domain, WAV version)
# and copies the best matching sounds into a "sounds" folder for PCStation.exe.
#
#   Double-click get_sounds.bat   (or run this file in PowerShell)
#
# Default target: <this folder>\output\sounds  (next to the built PCStation.exe)
# Other target:   powershell -File get_sounds.ps1 -Dest "D:\Games\Launcher\sounds"
#
# Missing files are skipped - the built-in synthesized sound is used for those.
param([string]$Dest = (Join-Path $PSScriptRoot 'output\sounds'))

$ErrorActionPreference = 'Stop'
try { [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12 } catch {}

$url = 'https://github.com/Calinou/kenney-interface-sounds/archive/master.zip'
$tmp = Join-Path $env:TEMP ('kenney_sfx_' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $tmp | Out-Null
$zip = Join-Path $tmp 'pack.zip'

try {
    Write-Host 'Downloading Kenney Interface Sounds (CC0) ...'
    Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing
    Expand-Archive -Path $zip -DestinationPath $tmp -Force

    # index every wav in the pack by lower-case name (without extension)
    $index = @{}
    Get-ChildItem -Path $tmp -Recurse -Filter *.wav | ForEach-Object { $index[$_.BaseName.ToLower()] = $_.FullName }
    Write-Host ("Found {0} WAV files in the pack." -f $index.Count)

    New-Item -ItemType Directory -Path $Dest -Force | Out-Null

    # PC Station sound name -> candidate files from the pack (first one that exists wins)
    $map = [ordered]@{
        move       = @('tick_001', 'tick_002', 'click_001')
        tab        = @('tick_003', 'click_002', 'select_001')
        select     = @('confirmation_001', 'select_001')
        back       = @('back_001', 'minimize_001', 'close_001')
        open       = @('open_001', 'maximize_001')
        close      = @('close_001', 'minimize_002')
        toggle     = @('switch_001', 'toggle_001')
        error      = @('error_001', 'error_003')
        launch     = @('confirmation_002', 'maximize_003')
        boot       = @('bong_001', 'confirmation_004')
        connect    = @('confirmation_004', 'glass_001')
        disconnect = @('minimize_004', 'drop_001')
        remove     = @('drop_002', 'scratch_001')
        success    = @('confirmation_003', 'glass_002')
    }

    foreach ($name in $map.Keys) {
        $picked = $null
        foreach ($cand in $map[$name]) {
            if ($index.ContainsKey($cand)) { $picked = $cand; break }
        }
        if ($picked) {
            Copy-Item -Path $index[$picked] -Destination (Join-Path $Dest ($name + '.wav')) -Force
            Write-Host ("  {0,-11} <- {1}" -f $name, $picked)
        } else {
            Write-Host ("  {0,-11} (no match, built-in sound stays)" -f $name)
        }
    }
    Write-Host ''
    Write-Host ("Done. Sounds are in: {0}" -f $Dest)
    Write-Host 'Keep the "sounds" folder next to PCStation.exe.'
}
finally {
    Remove-Item -Path $tmp -Recurse -Force -ErrorAction SilentlyContinue
}
