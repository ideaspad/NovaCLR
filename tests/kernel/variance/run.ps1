#requires -Version 7.2
# Independent Microsoft comparison plus an optional private R5 trace driver.
# Snapshot must contain the exact src/ and novaclr.lib produced by the same build.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [string]$Snapshot,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [switch]$ReferenceOnly,
    [switch]$AllowFinalizerGap
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $dn
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
if (!$ReferenceOnly) { $base = (Get-Item -LiteralPath $Snapshot).FullName }
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$opts = '-nologo','-noconfig','-nostdlib+','-langversion:14','-optimize+','-deterministic+','-warnaserror+',
    "-r:$ref/System.Runtime.dll","-r:$ref/System.Collections.dll"
Push-Location $work
try {
    & $dn $csc @opts -target:library -out:Cases.dll "$PSScriptRoot/Cases.cs"
    if ($LASTEXITCODE) { throw 'Fixture compilation failed' }
    & $dn $csc @opts -target:exe -r:Cases.dll "-r:$ref/System.Console.dll" -out:Reference.dll "$PSScriptRoot/Reference.cs"
    if ($LASTEXITCODE) { throw 'Oracle compilation failed' }
    '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"},"rollForward":"Disable"}}' |
        Set-Content -Encoding ascii Reference.runtimeconfig.json
    & $dn ./Reference.dll | Set-Content -Encoding ascii expected.tsv
    if ($LASTEXITCODE -or @(Get-Content expected.tsv).Count -ne 22) { throw 'Oracle failed' }
    Write-Host 'Microsoft .NET 10.0.14 checked 22 calls'
    if ($ReferenceOnly) { return }
    $crt = if ($Configuration -eq 'Debug') { '/MDd','/D_ITERATOR_DEBUG_LEVEL=0','/Od','/RTC1' } else { '/MD','/O2','/DNDEBUG' }
    $files = 'System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll'
    foreach ($file in $files) { Copy-Item -LiteralPath "$fx/$file" -Destination . }
    $lib = "$base/novaclr.lib"
    & cl.exe /nologo /EHsc /utf-8 /std:c++17 /W4 /WX @crt "/I$base/src" /sourceDependencies includes.json `
        "$PSScriptRoot/check.cpp" /Fe:check.exe /link $lib bcrypt.lib 2>&1 | Tee-Object build.log
    if ($LASTEXITCODE) { throw 'Review compilation failed' }
    $inputs = @($files) + @($PSCommandPath,"$PSScriptRoot/Cases.cs","$PSScriptRoot/Reference.cs",
        "$PSScriptRoot/check.cpp",$csc,$lib,"$base/src/prepare/enumeration_proof.cpp","$base/src/types/dispatch_map.cpp",
        "$base/src/types/dispatch_map.h","$base/src/types/assignability.cpp",
        'includes.json','Cases.dll','Reference.dll','check.exe','expected.tsv')
    Get-FileHash -LiteralPath $inputs | Select-Object Hash,Path | Export-Csv -LiteralPath hashes.csv
    & ./check.exe 2>&1 | Tee-Object -FilePath trace.log
    $exit = $LASTEXITCODE
    if ($exit -eq 3) {
        if (!$AllowFinalizerGap) { throw "List<T> execution remains incomplete. See $work/results.tsv" }
        Write-Warning "List<T> execution remains incomplete. See $work/results.tsv"
        return
    }
    if ($exit) { throw "Unexpected failure. Check $work/trace.log" }
} finally { Pop-Location }
