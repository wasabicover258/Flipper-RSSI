# Flashes the WRF firmware onto a BW16 over USB with the Realtek AmebaD upload tool.
# Run it YOURSELF in a terminal; it asks for confirmation before anything is written.
#
# Safety rules built in:
#   * Never "Erase All Flash": the FQBN always carries EraseFlash=Disable. The tool then writes only
#     km0_boot_all.bin @0x08000000, km4_boot_all.bin @0x08004000, km0_km4_image2.bin @0x08006000.
#   * -Target 5Ghost refuses to run until docs/RECOVERY.md records a successful browser-flasher run.
#   * The images about to be flashed must match dist/firmware/SHA256SUMS.txt byte for byte.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File tools\flash_firmware.ps1 -Port COM5 -Target TestBoard
#   powershell -ExecutionPolicy Bypass -File tools\flash_firmware.ps1 -Port COM5 -Target 5Ghost
#   add -ManualDownloadMode if automatic DTR/RTS entry fails (then: hold BURN, tap RST, release BURN)
param(
    [Parameter(Mandatory = $true)][string]$Port,
    [Parameter(Mandatory = $true)][ValidateSet("TestBoard", "5Ghost")][string]$Target,
    [string]$WorkDir = "$env:TEMP\wrfbuild",
    [switch]$ManualDownloadMode,
    [switch]$SkipBuild
)
$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
$Cli = Join-Path $Root "tools\arduino-cli\arduino-cli.exe"
$Auto = if($ManualDownloadMode) { "Disable" } else { "Enable" }
$Fqbn = "realtek:AmebaD:Ai-Thinker_BW16:EraseFlash=Disable,AutoUploadMode=$Auto"
$Out = Join-Path $Root "dist\firmware"
$Ver = [regex]::Match((Get-Content (Join-Path $Root "src\firmware\config.h") -Raw), 'WRF_FW_VERSION\s+"([0-9.]+)"').Groups[1].Value
if(-not $Ver) { throw "WRF_FW_VERSION not found in config.h" }

function Stop-Flash([string]$msg) { Write-Host "ABGEBROCHEN: $msg" -ForegroundColor Red; exit 1 }

# 1. Recovery proof (5Ghost board only)
if($Target -eq "5Ghost") {
    $rec = Get-Content (Join-Path $Root "docs\RECOVERY.md") -Encoding UTF8
    $ok = $rec | Where-Object { $_ -match '^\|\s*\d{1,2}\.\d{1,2}\.\d{4}\s*\|' -and $_ -match '(?i)erfolgreich|\bOK\b' }
    if(-not $ok) {
        Stop-Flash ("docs\RECOVERY.md enthaelt noch keinen erfolgreichen Durchlauf des Browser-Flashers. " +
            "Erst Schritt 1 aus docs\FLASH_AND_TEST.md ausfuehren und eintragen.")
    }
    Write-Host "Recovery-Nachweis gefunden:" -ForegroundColor Green
    $ok | ForEach-Object { Write-Host "  $_" }
}

# 2. Port exists
$ports = [System.IO.Ports.SerialPort]::GetPortNames()
if($ports -notcontains $Port) { Stop-Flash "Port $Port nicht gefunden. Vorhanden: $($ports -join ', ')" }

# 3. Build (writes dist/firmware and the images in the package tool folder)
if(-not $SkipBuild) {
    & powershell -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "build_firmware.ps1") -WorkDir $WorkDir
    if($LASTEXITCODE -ne 0) { Stop-Flash "Build fehlgeschlagen" }
}

$Drive = @('W','V','U','T','S','R') | Where-Object { -not (Test-Path "$($_):\") } | Select-Object -First 1
if(-not $Drive) { Stop-Flash "kein freier Laufwerksbuchstabe fuer subst" }
subst "$($Drive):" $WorkDir
try {
    $D = "$($Drive):"
    @"
board_manager:
  additional_urls:
    - https://github.com/Ameba-AIoT/ameba-arduino-d/raw/master/Arduino_package/package_realtek_amebad_index.json
directories:
  data: $D/ad
  downloads: $D/ad/staging
  user: $D/au
"@ | Out-File -Encoding ascii "$D\ac.yaml"

    # 4. The files the tool will send must equal dist/firmware (SHA256SUMS.txt)
    $Tools = Get-ChildItem "$D\ad\packages\realtek\tools\ameba_d_tools" -Directory | Select-Object -First 1
    $sums = @{}
    Get-Content "$Out\SHA256SUMS.txt" | ForEach-Object { $h, $n = $_ -split '\s+', 2; $sums[$n.Trim()] = $h }
    foreach($f in "km0_boot_all.bin", "km4_boot_all.bin", "km0_km4_image2.bin") {
        $h = (Get-FileHash "$($Tools.FullName)\$f" -Algorithm SHA256).Hash.ToLower()
        $want = $sums["wrf_bw16-$Ver-$f"]
        if($h -ne $want) { Stop-Flash "$f im Werkzeugordner ($h) passt nicht zu dist\firmware ($want)" }
        Write-Host ("  {0,-20} {1}  OK" -f $f, $h)
    }
    $img = (Get-Item "$($Tools.FullName)\km0_km4_image2.bin").Length
    $end = 0x08006000 + $img
    Write-Host ("  App-Bereich 0x08006000 .. 0x{0:X8} ({1} Byte); UID-Sektor ab 0x081FF000 liegt ausserhalb." -f $end, $img)
    if($end -gt 0x081FF000) { Stop-Flash "Image wuerde den letzten Flash-Sektor erreichen" }

    # 5. Confirmation
    Write-Host ""
    Write-Host "Ziel:   $Target an $Port" -ForegroundColor Yellow
    Write-Host "FQBN:   $Fqbn" -ForegroundColor Yellow
    Write-Host "Board VOM FLIPPER GETRENNT und nur per USB-C angeschlossen?" -ForegroundColor Yellow
    if($ManualDownloadMode) { Write-Host "Jetzt Download-Modus: BURN halten, RST kurz druecken, BURN loslassen." -ForegroundColor Yellow }
    $Erase = ($Fqbn -split ',') | Where-Object { $_ -match 'EraseFlash=' }
    if($Erase -notmatch 'EraseFlash=Disable$') { Stop-Flash "EraseFlash muss Disable sein" }
    $answer = Read-Host "Zum Flashen FLASH eintippen"
    if($answer -cne "FLASH") { Stop-Flash "nicht bestaetigt" }

    # 6. Upload (EraseFlash=Disable is part of the FQBN)
    # Show the exact tool command first (dry run: nothing is sent), then upload for real.
    & $Cli --config-file "$D\ac.yaml" upload --fqbn $Fqbn -p $Port --input-file "$D\build\km0_km4_image2.bin" --dry-run --verbose
    & $Cli --config-file "$D\ac.yaml" upload --fqbn $Fqbn -p $Port --input-file "$D\build\km0_km4_image2.bin" --verbose
    if($LASTEXITCODE -ne 0) { Stop-Flash "Upload fehlgeschlagen (Board bleibt im alten Zustand oder ist im Download-Modus; RST druecken)" }
    Write-Host "Fertig. RST druecken, dann: python tools\wrf_serial_test.py --port $Port" -ForegroundColor Green
}
finally {
    subst "$($Drive):" /D
}
