# Makes the release files from a finished build:
#   dist\Raf-<version>.zip          portable: plugin, install.ps1, manual, licences
#   dist\Raf-<version>-Setup.exe    installer, if Inno Setup 6.3 or newer is on this computer
#   dist\*.sha256                   one checksum file each
param([string]$Build = "", [string]$Out = "$PSScriptRoot\dist", [string]$Iscc = "")
$ErrorActionPreference = "Stop"
if (-not $Build) { $Build = if (Test-Path "$env:USERPROFILE\plugin-dev\build-raf") { "$env:USERPROFILE\plugin-dev\build-raf" } else { "$PSScriptRoot\build" } }
$bundle = "$Build\Raf_artefacts\Release\VST3\Raf.vst3"; $dll = "Contents\x86_64-win\Raf.vst3"
if (-not (Test-Path "$bundle\$dll")) { throw "Build the plugin first: $bundle" }

# The version is written in several files; they have to agree
function Read-Version([string]$file, [string]$pattern) {
    $m = [regex]::Match([IO.File]::ReadAllText("$PSScriptRoot\$file"), $pattern)
    if (-not $m.Success) { throw "No version found in $file" }
    return $m.Groups[1].Value
}
$version = Read-Version "CMakeLists.txt" 'project\(Raf VERSION ([\d.]+)'
$places = [ordered]@{
    "Installer\Raf.iss" = '#define AppVersion "([\d.]+)"'
    "README.md"         = 'Version ([\d.]+)'
    "README.tr.md"      = 'S\u00fcr\u00fcm ([\d.]+)'
    "docs\index.html"   = 'data-version>([\d.]+)<'
    "docs\manual.html"  = 'data-version>([\d.]+)<'
}
foreach ($f in $places.Keys) { $v = Read-Version $f $places[$f]; if ($v -ne $version) { throw "$f says $v, CMakeLists.txt says $version" } }
$built = [Diagnostics.FileVersionInfo]::GetVersionInfo("$bundle\$dll").FileVersion
if ($built -notlike "$version*") { throw "The built plugin is version $built, not $version" }

New-Item -ItemType Directory -Force $Out | Out-Null
$hash = (Get-FileHash "$bundle\$dll").Hash

# Portable zip
$stage = Join-Path ([IO.Path]::GetTempPath()) ("raf-package-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory $stage | Out-Null
try {
    Copy-Item $bundle "$stage\Raf.vst3" -Recurse
    foreach ($f in "install.ps1", "README.md", "README.tr.md", "LICENSE", "THIRD_PARTY_LICENSES.md") { Copy-Item "$PSScriptRoot\$f" $stage }
    New-Item -ItemType Directory "$stage\docs" | Out-Null; Copy-Item "$PSScriptRoot\docs\manual.html" "$stage\docs"; Copy-Item "$PSScriptRoot\docs\assets" "$stage\docs\assets" -Recurse      # the manual with its pictures
    $zip = "$Out\Raf-$version.zip"; if (Test-Path $zip) { Remove-Item $zip }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [IO.Compression.ZipFile]::CreateFromDirectory($stage, $zip, [IO.Compression.CompressionLevel]::Optimal, $false)

    # The plugin that comes out of the zip has to be the one that was built
    $check = "$stage-check"; [IO.Compression.ZipFile]::ExtractToDirectory($zip, $check)
    try { if ((Get-FileHash "$check\Raf.vst3\$dll").Hash -ne $hash) { throw "The plugin in the zip differs from the build" } } finally { Remove-Item $check -Recurse -Force }
} finally { Remove-Item $stage -Recurse -Force }
$files = @($zip)

# Installer
if (-not $Iscc) {
    $found = Get-Command iscc.exe -ErrorAction SilentlyContinue
    $Iscc = if ($found) { $found.Source } else { @("$env:ProgramFiles\Inno Setup 7\ISCC.exe", "${env:ProgramFiles(x86)}\Inno Setup 7\ISCC.exe", "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe", "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1 }
}
if ($Iscc) {
    & $Iscc /Q "/DBundle=$bundle" "/O$Out" "$PSScriptRoot\Installer\Raf.iss"
    if ($LASTEXITCODE) { throw "Inno Setup failed" }
    $files += "$Out\Raf-$version-Setup.exe"
} else { "Inno Setup was not found: no installer this time (choco install innosetup)" }

foreach ($f in $files) {
    $h = (Get-FileHash $f -Algorithm SHA256).Hash.ToLower(); $name = Split-Path $f -Leaf
    [IO.File]::WriteAllText("$f.sha256", "$h  $name`n")
    "{0}  {1}  ({2:N0} bytes)" -f $h, $name, (Get-Item $f).Length
}
"Raf.vst3 $version  $($hash.ToLower())"
