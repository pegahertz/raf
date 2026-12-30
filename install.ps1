# Copies Raf.vst3 to the shared VST3 folder of Windows (asks for administrator rights)
$src = Join-Path $PSScriptRoot "Raf.vst3"
$dst = "$env:CommonProgramFiles\VST3"
if (-not (Test-Path $src)) { throw "Raf.vst3 was not found next to this script: $src" }
$cmd = "New-Item -ItemType Directory -Force '$dst' | Out-Null; Copy-Item -LiteralPath '$($src -replace "'", "''")' -Destination '$dst' -Recurse -Force -ErrorAction Stop"
$p = Start-Process powershell -Verb RunAs -Wait -PassThru -WindowStyle Hidden -ArgumentList "-NoProfile", "-Command", "`"try { $cmd; exit 0 } catch { exit 1 }`""
$a = "$src\Contents\x86_64-win\Raf.vst3"; $b = "$dst\Raf.vst3\Contents\x86_64-win\Raf.vst3"
if ($p.ExitCode -eq 0 -and (Test-Path $b) -and (Get-FileHash $a).Hash -eq (Get-FileHash $b).Hash) { "Installed: $dst\Raf.vst3" }
else { "Not installed. If FL Studio is open, close it and try again: the file is locked while Raf is loaded." }
