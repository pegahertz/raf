# Runs the test sections side by side and prints their results. The exit code is the number of failed sections.
#   .\test.ps1                                  everything
#   .\test.ps1 -Ci                              only what needs no desktop, no other plugins and no quiet computer
#   .\test.ps1 -Hosted "kHs Gain","Other"       installed VST3s to host
#   .\test.ps1 -Extra "compat `"C:\old\Raf.vst3`""
param([string[]]$Hosted = @("kHs Gain"), [string]$Out = "$env:TEMP\raf-test", [int]$Timeout = 0, [switch]$Ci, [switch]$OnlyHosted, [string[]]$Extra = @(), [int]$Jobs = 0, [string]$Build = "")
if (-not $Build) { $Build = if (Test-Path "$env:USERPROFILE\plugin-dev\build-raf") { "$env:USERPROFILE\plugin-dev\build-raf" } else { "$PSScriptRoot\build" } }
$exe = "$Build\RafTests_artefacts\Release\RafTests.exe"; $vst = "$Build\Raf_artefacts\Release\VST3\Raf.vst3"
if (-not (Test-Path $exe)) { "The test program is missing: $exe"; exit 99 }
New-Item -ItemType Directory -Force "$Out\ui" | Out-Null
if (-not $Jobs) { $Jobs = if ($Ci) { [Environment]::ProcessorCount } else { 64 } }
if (-not $Timeout) { $Timeout = if ($Ci) { 900 } else { 120 } }

$env:RAF_QUARANTINE = "1"                    # code that touches a deleted object crashes for certain (see TestMain.cpp)
$env:RAF_NO_TIMING = if ($Ci) { "1" } else { "" }      # shared build machines: report CPU load, do not judge it

# Headless: DSP, safety, saving, patches, automation
$parallel = @("stress 0/4", "stress 1/4", "stress 2/4", "stress 3/4", "quality", "xover", "effects", "engine", "envelope", "theme", "themefolder", "state", "modes 0", "modes 1", "modes 2", "modes 3", "offline", "audit", "patches", "patchsafety", "live", "automation", "mseg", "undo", "ab", "tshape", "autogain", "midside", "sidealign", "proside", "crossmod", "polypitch", "eqsolo", "fuse", "blowup 0/4", "blowup 1/4", "blowup 2/4", "blowup 3/4", "transient", "delta", "valuetext", "presets 0/4", "presets 1/4", "presets 2/4", "presets 3/4", "level27", "trust", "hostbypass", "hostbusy", "tail")
# Headless as well, but they measure CPU time: one at a time unless timing is off
$timed = @("host", "proeq", "eqduck", "ottsmooth", "linsplit", "guard", "pitch", "compmodes", "scalelock", "erosion", "ott", "ottonset", "match", "fixes27", "drive27", "limit27", "reverb27", "filter27", "motion27")
# Need a desktop: pictures can be drawn side by side; mouse, focus and window tests cannot
$pictures = @("ui", "phase2shots", "phase3shots", "round1shots", "round2shots", "round3shots") | ForEach-Object { "$_ `"$Out\ui`"" }
$desktop = @("listhover", "mouse", "msegui", "phase2ui", "phase3ui", "round1ui", "round2ui", "round3ui", "flkeys", "valueui `"$Out\ui`"", "hostmenu", "automationvst `"$vst`"", "valuevst `"$vst`"")

$Hosted = @($Hosted | ForEach-Object { $_ -split ',' } | Where-Object { $_ }); $Extra = @($Extra | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$side = @(); $alone = @()
if ($Ci) { $side = $parallel + $timed }
else {
    if (-not $OnlyHosted) { $side = $parallel + $pictures; $alone = $timed + $desktop + @("focus `"$($Hosted[0])`"") }
    $side += $Hosted | ForEach-Object { "hosted `"$_`""; "abvst `"$_`""; "valuehosted `"$_`""; "hosted27 `"$_`""; "trusthosted `"$_`"" }
}
$side += $Extra

$script:bad = 0; $script:n = 0
function Start-Section([string]$a) { $script:n++; $f = "$Out\t$($script:n)"; $p = Start-Process $exe -ArgumentList $a -PassThru -NoNewWindow -RedirectStandardOutput "$f.txt" -RedirectStandardError "$f.err"; $null = $p.Handle; [pscustomobject]@{ a = $a; p = $p; f = $f } }
function Stop-Section($j, [double]$ms) {
    if (-not $j.p.WaitForExit([int][math]::Max(1, $ms))) { $j.p.Kill(); $script:bad++; "=== $($j.a): TIMEOUT" } else { if ($j.p.ExitCode) { $script:bad++ }; "=== $($j.a): exit $($j.p.ExitCode)" }
    Get-Content "$($j.f).txt" -Encoding UTF8 | Where-Object { $_ -match 'FAIL|passed|param|note' }
}

$end = (Get-Date).AddSeconds($Timeout); $running = New-Object Collections.ArrayList
foreach ($a in $side) {
    while (@($running | Where-Object { -not $_.p.HasExited }).Count -ge $Jobs -and (Get-Date) -lt $end) { Start-Sleep -Milliseconds 50 }
    [void]$running.Add((Start-Section $a))
}
foreach ($j in $running) { Stop-Section $j ($end - (Get-Date)).TotalMilliseconds }
foreach ($a in $alone) { Stop-Section (Start-Section $a) 90000 }
"$($script:n) sections, $($script:bad) failed"
exit $script:bad
