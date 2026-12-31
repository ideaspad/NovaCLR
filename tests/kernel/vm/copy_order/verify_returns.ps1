#requires -Version 7.0
# Check the private preparation proof independently of any executing code.
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [switch]$Unoptimized
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new evidence directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $dn
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$framework = @('System.Private.CoreLib', 'System.Runtime', 'System.Collections') |
    ForEach-Object { "$fx/$_.dll" }
if ((Get-FileHash -LiteralPath $framework[0]).Hash -ne '69D56E12535D3A8F2F8F89AC8F97577E6DC788D26F2E7B69BE8FB5F6FF17FF28') {
    throw 'Unexpected framework identity'
}
$sourceRoot = (Get-Item -LiteralPath $Source).FullName
$prefixRoot = (Get-Item -LiteralPath $Prefix).FullName
$library = "$prefixRoot/lib/novaclr.lib"
$include = "$sourceRoot/src"
$compiler = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
$opt = if ($Unoptimized) { '-optimize-' } else { '-optimize+' }
$common = @('-nologo', '-warnaserror+', '-nostdlib+', '-noconfig', '-deterministic+', '-langversion:14',
            $opt, "-r:$ref/System.Runtime.dll")
$native = @('/nologo', '/utf-8', '/W4', '/WX')
if ($Configuration -eq 'Debug') { $native += '/MDd','/Od','/RTC1','/D_ITERATOR_DEBUG_LEVEL=0' }
else { $native += '/MD','/O2','/DNDEBUG' }

Push-Location $work
try {
    & $dn $csc @common -target:library -out:Probes.dll "$PSScriptRoot/Proofs.cs"
    if ($LASTEXITCODE) { throw 'Probe fixture compilation failed' }
    & $compiler @native /std:c++17 /EHsc "/I$include" "$PSScriptRoot/vector_returns_test.cpp" /Fe:proof.exe /link $library bcrypt.lib
    if ($LASTEXITCODE) { throw 'Probe compilation failed' }
    & ./proof.exe Probes.dll $fx > proof.txt 2> proof.err
    $result = $LASTEXITCODE
    Get-Content proof.txt,proof.err
    $paths = @($PSCommandPath,"$PSScriptRoot/Proofs.cs","$PSScriptRoot/vector_returns_test.cpp",
        "$include/prepare/vector_returns.h",$dn,$csc,"$ref/System.Runtime.dll",$library,$compiler,
        'Probes.dll','proof.exe','proof.txt','proof.err') + $framework
    Get-FileHash -LiteralPath $paths | Export-Csv -LiteralPath hashes.csv
    if ($result) { throw 'Incorrect array fact' }
} finally {
    Pop-Location
}
