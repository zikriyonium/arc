<#
 Flash Zikriyonium Arc to an ESP32 over USB (Windows PowerShell).
 Usage:  .\tools\flash.ps1 -Port COM5 [-Dir build\wroom32_devkit] [-Monitor]
 Writes the boot stage at 0x1000 and the signed kernel image at 0x10000.
 Requires: Python 3 and `pip install esptool pyserial`.
#>
param(
    [Parameter(Mandatory = $true)][string]$Port,
    [string]$Dir = "build\wroom32_devkit",
    [int]$Baud = 460800,
    [switch]$Monitor
)
$ErrorActionPreference = "Stop"
$boot   = Join-Path $Dir "boot\arc_boot.bin"
$kernel = Join-Path $Dir "kernel\arc_kernel.arcimg"
foreach ($f in @($boot, $kernel)) {
    if (-not (Test-Path $f)) { throw "Missing $f (build first with 'make image')" }
}
python -m esptool --chip esp32 --port $Port --baud $Baud write-flash `
    --flash-mode dio --flash-freq 40m --flash-size 4MB `
    0x1000 $boot 0x10000 $kernel
if ($LASTEXITCODE -ne 0) { throw "Flashing failed" }
if ($Monitor) { python -m serial.tools.miniterm $Port 115200 }
