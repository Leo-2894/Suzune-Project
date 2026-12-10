# Builds the release executable and stages exactly the files the installer ships (Issue #105).
# Run inside a Visual Studio developer prompt (needs cmake, ninja, VCToolsRedistDir):
#   powershell -File installer\package.ps1 -Out <new folder>
param([Parameter(Mandatory)][string]$Out)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if (-not $env:VCToolsRedistDir) { throw 'Run this inside a Visual Studio developer prompt (VCToolsRedistDir is not set).' }
if (Test-Path $Out) { throw "The output folder already exists: $Out" }

$build = Join-Path $root 'build-dist'
cmake -S $root -B $build -G Ninja -DSUZUNE_DIST=ON -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE) { throw 'cmake configure failed' }
cmake --build $build --target suzune
if ($LASTEXITCODE) { throw 'build failed' }

New-Item -ItemType Directory -Force $Out | Out-Null
function Copy-To($source, $folder) {
    $target = if ($folder) { Join-Path $Out $folder } else { $Out }
    New-Item -ItemType Directory -Force $target | Out-Null
    Copy-Item -LiteralPath $source -Destination $target
}
Copy-To (Join-Path $build 'suzune.exe') ''
# Only files tracked by git: a private persona or picture lying in the working copy is never packaged.
foreach ($pair in @(@('web', 'web'), @('personas', 'personas'), @('prompts', 'prompts'))) {
    $files = git -C $root ls-files -- $pair[0]
    if (-not $files) { throw "no tracked files in $($pair[0])" }
    foreach ($f in $files) { Copy-To (Join-Path $root $f) $pair[1] }
}
foreach ($f in 'kokoro_worker.py', 'voice.json', 'requirements.lock') { Copy-To (Join-Path $root "tools\kokoro\$f") 'kokoro' }

# Visual C++ runtime, unmodified, from the Visual Studio redistributable folder. The voice installer puts these next to
# its private Python, so the user does not have to install the redistributable package.
$crt = Get-ChildItem (Join-Path $env:VCToolsRedistDir 'x64') -Directory -Filter 'Microsoft.VC*.CRT' | Select-Object -First 1
if (-not $crt) { throw 'Visual C++ redistributable folder not found' }
foreach ($f in 'msvcp140.dll', 'msvcp140_1.dll', 'vcruntime140.dll', 'vcruntime140_1.dll') { Copy-To (Join-Path $crt.FullName $f) 'vcrt' }

Copy-To (Join-Path $root 'THIRD_PARTY.md') 'licenses'
$webview = Get-ChildItem (Join-Path $build '_deps') -Directory -Filter 'webview2-*' | Select-Object -First 1
Copy-Item (Join-Path $webview.FullName 'LICENSE.txt') (Join-Path $Out 'licenses\WebView2-LICENSE.txt')
Copy-Item (Join-Path $webview.FullName 'NOTICE.txt') (Join-Path $Out 'licenses\WebView2-NOTICE.txt')
Copy-To (Join-Path $PSScriptRoot 'Microsoft-VC-runtime.txt') 'licenses'

# This file tells the app it is an installed copy: it then uses the user folder, not the folder above itself.
Set-Content -Path (Join-Path $Out 'installed.txt') -Encoding utf8 -Value 'Installed copy of Suzune. Do not delete.'

$version = [regex]::Match((Get-Content (Join-Path $root 'CMakeLists.txt') -Raw), 'project\(Suzune VERSION ([\d.]+)').Groups[1].Value
if (-not $version) { throw 'version not found in CMakeLists.txt' }
Set-Content -Path "$Out.version" -Encoding ascii -Value $version
Write-Host "staged $version in $Out"
