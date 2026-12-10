# Every .exe/.dll/.pyd under -Root may only need DLLs that are part of Windows or that are inside -Root (Issue #105 ST-02).
# The Visual C++ runtime does not count as part of Windows, and debug runtimes are never allowed.
# This is a static check: it reads the import tables, so it also holds on a PC without the redistributable package.
param([Parameter(Mandatory)][string]$Root)
$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$dumpbin = & $vswhere -latest -products * -find 'VC\Tools\MSVC\**\bin\Hostx64\x64\dumpbin.exe' | Select-Object -First 1
if (-not $dumpbin) { throw 'dumpbin.exe not found' }

$binaries = @(Get-ChildItem -LiteralPath $Root -Recurse -File | Where-Object { $_.Extension -in '.exe', '.dll', '.pyd' })
if (-not $binaries) { throw "no binaries under $Root" }
$inside = @{}
foreach ($b in $binaries) { $inside[$b.Name.ToLowerInvariant()] = $true }

$bad = @()
foreach ($b in $binaries) {
    $text = & $dumpbin /nologo /dependents $b.FullName
    if ($LASTEXITCODE) { throw "dumpbin failed for $($b.FullName)" }
    $needs = @($text | ForEach-Object { if ($_ -match '^\s+(\S+\.dll)\s*$') { $Matches[1].ToLowerInvariant() } })
    foreach ($n in $needs) {
        if ($n -match '^(ucrtbased|(vcruntime|msvcp|concrt|vccorlib|vcomp)\d+(_\w+)?d)\.dll$') { $bad += "$($b.Name) -> $n (debug runtime)" }
        elseif ($inside.ContainsKey($n)) { }
        elseif ($n -match '^(vcruntime|msvcp|concrt|vccorlib|vcomp)\d') { $bad += "$($b.Name) -> $n (Visual C++ runtime outside the folder)" }
        elseif ($n -match '^(api|ext)-ms-') { }
        elseif (-not (Test-Path (Join-Path $env:SystemRoot "System32\$n"))) { $bad += "$($b.Name) -> $n (not part of Windows)" }
    }
    Write-Host "$($b.Name): $($needs -join ' ')"
}
if ($bad) { $bad | ForEach-Object { Write-Host "BAD $_" }; throw "$($bad.Count) unmet dependencies" }
Write-Host "checked $($binaries.Count) binaries under ${Root}: ok"
