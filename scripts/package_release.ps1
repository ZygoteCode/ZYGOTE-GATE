<#
.SYNOPSIS
    Packages the Release build into distributable archives under dist/.

.DESCRIPTION
    Produces, for version X.Y.Z:
      ZYGOTE-GATE-vX.Y.Z-windows-x64-VST3.zip        "ZYGOTE GATE.vst3" bundle + LICENSE + notices + INSTALL.txt
      ZYGOTE-GATE-vX.Y.Z-windows-x64-Standalone.zip  "ZYGOTE GATE.exe" + LICENSE + notices + INSTALL.txt
      SHA256SUMS.txt
    The version is read from the top-level CMakeLists.txt and checked against the VST3 moduleinfo.json.
#>
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

$cmake = Get-Content (Join-Path $root 'CMakeLists.txt') -Raw
if ($cmake -notmatch 'VERSION\s+(\d+\.\d+\.\d+)') { throw 'Cannot read the project version from CMakeLists.txt' }
$version = $matches[1]

$art = Join-Path $root 'build\release\Source\ZygoteGate_artefacts\Release'
$vst3 = Join-Path $art 'VST3\ZYGOTE GATE.vst3'
$exe = Join-Path $art 'Standalone\ZYGOTE GATE.exe'
foreach ($p in @($vst3, $exe)) { if (-not (Test-Path $p)) { throw "Missing build artefact: $p (run scripts\build.ps1 first)" } }

$moduleInfo = Get-Content (Join-Path $vst3 'Contents\Resources\moduleinfo.json') -Raw
if ($moduleInfo -notmatch [regex]::Escape("""Version"": ""$version""")) { throw "moduleinfo.json does not report version $version" }

$dist = Join-Path $root 'dist'
if (Test-Path $dist) { Remove-Item -Recurse -Force $dist }
New-Item -ItemType Directory -Path $dist | Out-Null

$install = @"
ZYGOTE GATE $version - adaptive gate, downward expander and true-peak limiter
https://github.com/ZygoteCode/ZYGOTE-GATE

VST3 installation (Windows 10/11 x64)
1. Copy the whole "ZYGOTE GATE.vst3" folder to
   C:\Program Files\Common Files\VST3\
   (administrator rights are required for that folder).
2. Rescan plug-ins in your host. The plug-in appears as "ZYGOTE GATE" by "ZygoteCode",
   category Fx | Dynamics. An optional stereo sidechain input is available for external keying.

Standalone
Run "ZYGOTE GATE.exe" and choose the audio device in its settings.

Notes
- Latency is reported to the host: 4.5 ms (216 samples) at 48 kHz with the default settings. It
  depends on the Latency Mode (Standard, Compact, Compact TP, or Zero = no latency), the lookahead
  and the oversampling; hosts re-align automatically.
- The neural gate is optional and off by default. LIVE adds 0 to 10.7 ms, STUDIO 43 or 85 ms. The
  presets of the category "Neural" turn it on.
- The binaries are not code-signed. No Visual C++ redistributable is required.
- Licence: GNU Affero General Public License v3.0 (LICENSE). The complete corresponding source code
  is available at https://github.com/ZygoteCode/ZYGOTE-GATE (tag v$version).
  Third-party components: THIRD_PARTY_NOTICES.md.
"@

function New-Package ([string]$name, [string[]]$items) {
    $stage = Join-Path $dist "stage-$name"
    New-Item -ItemType Directory -Path $stage | Out-Null
    foreach ($i in $items) { Copy-Item -Recurse -Path $i -Destination $stage }
    Copy-Item (Join-Path $root 'LICENSE') $stage
    Copy-Item (Join-Path $root 'THIRD_PARTY_NOTICES.md') $stage
    Set-Content -Path (Join-Path $stage 'INSTALL.txt') -Value $install -Encoding ascii
    $zip = Join-Path $dist "ZYGOTE-GATE-v$version-windows-x64-$name.zip"
    # bsdtar (tar.exe, built into Windows 10/11) writes standard '/' separators; Compress-Archive and
    # ZipFile in Windows PowerShell 5.1 (.NET Framework) write '\', which is not ZIP-conformant.
    $names = @(Get-ChildItem $stage | ForEach-Object { $_.Name })
    & "$env:SystemRoot\System32\tar.exe" -a -c -f $zip -C $stage @names
    if ($LASTEXITCODE -ne 0) { throw "tar failed for $zip" }
    Remove-Item -Recurse -Force $stage
    return $zip
}

$zips = @(
    (New-Package 'VST3' @($vst3)),
    (New-Package 'Standalone' @($exe))
)

$sums = foreach ($z in $zips) { '{0}  {1}' -f (Get-FileHash -Algorithm SHA256 $z).Hash.ToLower(), (Split-Path -Leaf $z) }
Set-Content -Path (Join-Path $dist 'SHA256SUMS.txt') -Value $sums -Encoding ascii

Write-Host "Packaged ZYGOTE GATE ${version}:"
Get-ChildItem $dist | ForEach-Object { '{0,-52} {1,10:N0} bytes' -f $_.Name, $_.Length }
