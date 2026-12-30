# Builds Raf with the newest Visual Studio on this computer.
#   .\build.ps1                      plugin and tests
#   .\build.ps1 -Target Raf_VST3     plugin only
#   .\build.ps1 -Clean               from scratch
#   .\build.ps1 -Toolset 14.44 -Sdk 10.0.22621.0
#                                    as the releases are built. Another compiler rounds /fp:fast code differently, and the
#                                    math functions linked into the plugin come from the Windows SDK: with other versions
#                                    some sounds differ slightly and some bit-exact tests fail
param([string]$Target = "", [string]$Build = "", [string]$Toolset = "", [string]$Sdk = "", [switch]$Clean)
$ErrorActionPreference = "Stop"

# Default folder: outside the source tree if %USERPROFILE%\plugin-dev exists, otherwise .\build
if (-not $Build) { $Build = if (Test-Path "$env:USERPROFILE\plugin-dev") { "$env:USERPROFILE\plugin-dev\build-raf" } else { "$PSScriptRoot\build" } }

$installer = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer"
if (-not (Test-Path "$installer\vswhere.exe")) { throw "Visual Studio (or its Build Tools) with the C++ workload is needed" }
$vs = & "$installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "Visual Studio (or its Build Tools) with the C++ workload is needed" }

# Take the compiler environment into this session
$env:PATH = "$installer;$env:PATH"      # vcvars looks for vswhere in PATH
$version = if ($Toolset) { "-vcvars_ver=$Toolset" } else { "" }
cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" $Sdk $version >nul && set" | ForEach-Object { if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($matches[1])" -Value $matches[2] } }

if (-not $env:VCToolsVersion) { throw "Visual Studio does not have this compiler or Windows SDK (toolset '$Toolset', SDK '$Sdk')" }
if ($Toolset -and "$env:VCToolsVersion" -notlike "$Toolset*") { throw "The MSVC $Toolset tools are not installed (found: $env:VCToolsVersion)" }
if ($Sdk -and "$env:WindowsSDKVersion".TrimEnd("\") -ne $Sdk) { throw "The Windows SDK $Sdk is not installed (found: $env:WindowsSDKVersion)" }

# The CMake and Ninja that come with Visual Studio, otherwise those in PATH
function Find-Tool([string]$bundled, [string]$name) {
    if (Test-Path $bundled) { return $bundled }
    $found = Get-Command $name -ErrorAction SilentlyContinue
    if (-not $found) { throw "$name was not found" }
    return $found.Source
}
$ck = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake"
$cmake = Find-Tool "$ck\CMake\bin\cmake.exe" "cmake"
$ninja = Find-Tool "$ck\Ninja\ninja.exe" "ninja"

if ($Clean -and (Test-Path "$Build\CMakeCache.txt")) { & $cmake --build $Build --target clean }
if (-not (Test-Path "$Build\build.ninja")) {
    & $cmake -S $PSScriptRoot -B $Build -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" -DCMAKE_BUILD_TYPE=Release
    if ($LASTEXITCODE) { throw "CMake could not configure the project" }
}
if ($Target) { & $cmake --build $Build --target $Target } else { & $cmake --build $Build --target Raf_VST3 RafTests }
if ($LASTEXITCODE) { exit 1 }
Write-Host "Done: $Build\Raf_artefacts\Release\VST3\Raf.vst3"
