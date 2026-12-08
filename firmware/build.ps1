param(
    [string]$SdkPath = (Join-Path $PSScriptRoot '..\.tools\pico-sdk'),
    [string]$ToolchainPath = $env:PICO_TOOLCHAIN_PATH,
    [string]$CMake = (Join-Path $PSScriptRoot '..\.tools\python\cmake\data\bin\cmake.exe'),
    [string]$Ninja = (Join-Path $PSScriptRoot '..\.tools\python\bin\ninja.exe'),
    [string]$Picotool = (Join-Path $PSScriptRoot '..\.tools\picotool\picotool\picotool.exe')
)
$ErrorActionPreference = 'Stop'
if (-not $ToolchainPath) {
    $compiler = Get-ChildItem -Path "$env:LOCALAPPDATA\Arduino15\packages\rp2040\tools\pqt-gcc\*\bin\arm-none-eabi-gcc.exe" -ErrorAction SilentlyContinue | Select-Object -Last 1
    if ($compiler) { $ToolchainPath = Split-Path (Split-Path $compiler.FullName) }
}
if (-not $ToolchainPath) { throw 'Pass -ToolchainPath with the Arm GCC installation directory.' }
$env:PICO_SDK_PATH = (Resolve-Path -LiteralPath $SdkPath).Path
$buildDirectory = Join-Path $PSScriptRoot 'build'
$releaseDirectory = Join-Path $PSScriptRoot 'release'
New-Item -ItemType Directory -Path $releaseDirectory -Force | Out-Null
& $CMake -S $PSScriptRoot -B $buildDirectory -G Ninja "-DCMAKE_MAKE_PROGRAM=$Ninja" "-DPICO_TOOLCHAIN_PATH=$ToolchainPath" -DPICO_NO_PICOTOOL=1 -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE) { throw 'Configuration failed' }
& $CMake --build $buildDirectory --parallel 6
if ($LASTEXITCODE) { throw 'Build failed' }
foreach ($role in @('target','reader')) {
    & $Picotool uf2 convert (Join-Path $buildDirectory "greycat_$role.elf") (Join-Path $releaseDirectory "greycat-$role.uf2") --family rp2350-arm-s --abs-block
    if ($LASTEXITCODE) { throw "UF2 packaging failed: $role" }
    & $Picotool info -a (Join-Path $releaseDirectory "greycat-$role.uf2")
    if ($LASTEXITCODE) { throw "UF2 inspection failed: $role" }
}
python (Join-Path $PSScriptRoot 'verify_release.py')
if ($LASTEXITCODE) { throw 'Release verification failed' }
