# Builds the WRF firmware for the BW16 (Realtek AmebaD Arduino package 3.1.7, board Ai-Thinker BW16).
# BUILD ONLY - this script never uploads or flashes anything.
#
# The package's GCC 6.5 cannot handle paths longer than 260 characters. The script therefore
# maps a short work folder to a temporary drive letter (subst) and removes the mapping at the end.
#
# Usage:  powershell -ExecutionPolicy Bypass -File tools\build_firmware.ps1 [-WorkDir C:\wrfbuild]
param(
    [string]$WorkDir = "$env:TEMP\wrfbuild"
)
$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
$Cli = Join-Path $Root "tools\arduino-cli\arduino-cli.exe"
$Fqbn = "realtek:AmebaD:Ai-Thinker_BW16"
# single source of the version: src/firmware/config.h
$Ver = [regex]::Match((Get-Content (Join-Path $Root "src\firmware\config.h") -Raw), 'WRF_FW_VERSION\s+"([0-9.]+)"').Groups[1].Value
if(-not $Ver) { throw "WRF_FW_VERSION not found in config.h" }
$IndexUrl = "https://github.com/Ameba-AIoT/ameba-arduino-d/raw/master/Arduino_package/package_realtek_amebad_index.json"

# arduino-cli 1.6.0 is not stored in the repository: fetch the official build and check it.
$CliZipUrl = "https://downloads.arduino.cc/arduino-cli/arduino-cli_1.6.0_Windows_64bit.zip"
$CliZipSha = "2769b9b282ce597db9679d8ec14d726d57004ca4205ef4d7a795bf36b6cdc9d8"
$CliExeSha = "dcdb8823469d2590fbc9690d704efeebb458077ee249dbaae10556140be1f4c2"
if(-not (Test-Path $Cli)) {
    $zip = Join-Path $env:TEMP "arduino-cli_1.6.0_Windows_64bit.zip"
    Invoke-WebRequest -Uri $CliZipUrl -OutFile $zip -UseBasicParsing
    if((Get-FileHash $zip -Algorithm SHA256).Hash.ToLower() -ne $CliZipSha) { throw "arduino-cli zip: unexpected SHA-256" }
    Expand-Archive $zip -DestinationPath (Split-Path $Cli) -Force
}
if((Get-FileHash $Cli -Algorithm SHA256).Hash.ToLower() -ne $CliExeSha) { throw "arduino-cli.exe: unexpected SHA-256" }

New-Item -ItemType Directory -Force $WorkDir | Out-Null
$Drive = @('W','V','U','T','S','R') | Where-Object { -not (Test-Path "$($_):\") } | Select-Object -First 1
if(-not $Drive) { throw "no free drive letter for subst" }
subst "$($Drive):" $WorkDir
try {
    $D = "$($Drive):"
    @"
board_manager:
  additional_urls:
    - $IndexUrl
directories:
  data: $D/ad
  downloads: $D/ad/staging
  user: $D/au
"@ | Out-File -Encoding ascii "$D\ac.yaml"

    & $Cli --config-file "$D\ac.yaml" core update-index | Out-Null
    & $Cli --config-file "$D\ac.yaml" core install "realtek:AmebaD@3.1.7"

    # Arduino wants <folder>/<folder>.ino; copy only the firmware sources (not tests/)
    $Sk = "$D\fw"
    New-Item -ItemType Directory -Force $Sk | Out-Null
    Get-ChildItem "$Root\src\firmware" -File | Where-Object { $_.Extension -in '.c','.h','.cpp' } |
        Copy-Item -Destination $Sk -Force
    Copy-Item "$Root\src\firmware\firmware.ino" "$Sk\fw.ino" -Force

    $Build = "$D\build"
    & $Cli --config-file "$D\ac.yaml" compile --fqbn $Fqbn --warnings all --build-path $Build $Sk
    if($LASTEXITCODE -ne 0) { throw "compile failed" }

    # The upload tool flashes exactly these three files from the package tool folder
    # (km0_boot_all.bin @0x08000000, km4_boot_all.bin @0x08004000, km0_km4_image2.bin @0x08006000).
    $Tools = Get-ChildItem "$D\ad\packages\realtek\tools\ameba_d_tools" -Directory | Select-Object -First 1
    $Out = Join-Path $Root "dist\firmware"
    New-Item -ItemType Directory -Force $Out | Out-Null
    Get-ChildItem $Out -Filter "wrf_bw16-*" | Remove-Item -Force
    Copy-Item "$($Tools.FullName)\km0_boot_all.bin" "$Out\wrf_bw16-$Ver-km0_boot_all.bin" -Force
    Copy-Item "$($Tools.FullName)\km4_boot_all.bin" "$Out\wrf_bw16-$Ver-km4_boot_all.bin" -Force
    Copy-Item "$($Tools.FullName)\km0_km4_image2.bin" "$Out\wrf_bw16-$Ver-km0_km4_image2.bin" -Force
    # RAM flashloader the upload protocol loads first (used by the web flasher in site/)
    Copy-Item "$($Tools.FullName)\imgtool_flashloader_amebad.bin" "$Out\wrf_bw16-$Ver-imgtool_flashloader_amebad.bin" -Force
    Copy-Item "$Build\application.axf" "$Out\wrf_bw16-$Ver-application.axf" -Force
    Get-FileHash "$Out\*.bin" -Algorithm SHA256 | ForEach-Object { "$($_.Hash.ToLower())  $(Split-Path -Leaf $_.Path)" } |
        Out-File -Encoding ascii "$Out\SHA256SUMS.txt"
    Get-Content "$Out\SHA256SUMS.txt"
}
finally {
    subst "$($Drive):" /D
}
