#requires -Version 7.0
# Internal VM test. Use the exact source revision that produced the library.
param(
    [Parameter(Mandatory)][string]$Prefix,
    [string]$SourceRoot = (Join-Path $PSScriptRoot '../../..'),
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$cl = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$core = Join-Path $sdk 'shared/Microsoft.NETCore.App/10.0.14/System.Private.CoreLib.dll'
$src = (Get-Item -LiteralPath "$SourceRoot/src").FullName
$lib = if (Test-Path -LiteralPath "$Prefix/lib/novaclr.lib") {
    (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
} else {
    (Get-Item -LiteralPath "$Prefix/novaclr.lib").FullName
}
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
Copy-Item -LiteralPath "$PSScriptRoot/DelegateTargets.cs", "$PSScriptRoot/delegate_target_test.cpp" -Destination $work
Push-Location -LiteralPath $work
try {
    & $dn $csc -nologo -noconfig -nostdlib+ -langversion:14 -target:exe -deterministic+ -optimize+ -warnaserror+ "-r:$core" -out:DelegateTargets.dll DelegateTargets.cs
    if ($LASTEXITCODE) { throw 'Failed to build delegate fixture' }
    '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}' |
        Set-Content -LiteralPath DelegateTargets.runtimeconfig.json -Encoding utf8NoBOM
    & $dn DelegateTargets.dll
    if ($LASTEXITCODE) { throw 'Microsoft delegate comparison failed' }
    Write-Output 'Microsoft delegate comparison OK'
    $mode = if ($Configuration -eq 'Debug') { @('/MDd','/D_ITERATOR_DEBUG_LEVEL=0','/Od','/RTC1') } else { @('/MD','/O2','/DNDEBUG') }
    & $cl /nologo /std:c++17 /W4 /WX /EHsc /utf-8 @mode "/I$src" /sourceDependencies headers.json delegate_target_test.cpp /Fe:verify.exe /link $lib bcrypt.lib
    if ($LASTEXITCODE) { throw 'Failed to compile the delegate trace' }
    Get-FileHash -LiteralPath @($PSCommandPath, $dn, $cl, $csc, $core, $lib, 'DelegateTargets.cs',
        'DelegateTargets.runtimeconfig.json', 'DelegateTargets.dll', 'delegate_target_test.cpp', 'verify.exe',
        'headers.json') | Select-Object Path, Hash | Export-Csv -LiteralPath hashes.csv
    & .\verify.exe DelegateTargets.dll $core 2>&1 | Tee-Object -FilePath result.log
    if ($LASTEXITCODE) { throw 'Delegate trace failed' }
} finally {
    Pop-Location
}
