#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release'
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $dn
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$src = (Get-Item "$PSScriptRoot/../../../src").FullName
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
Push-Location $work
try {
    $params = (1..1023 | ForEach-Object { "object a$_" }) -join ','
    "namespace ValueBinding; public partial class Entry { public static object Wide($params) => a1023; }" |
        Set-Content -Encoding ascii Wide.cs
    & $dn $csc -nologo -noconfig -nostdlib+ -langversion:14 -optimize+ -deterministic+ -warnaserror+ `
        "-r:$ref/System.Runtime.dll" -target:library -out:Entry.dll "$PSScriptRoot/Entry.cs" Wide.cs
    if ($LASTEXITCODE) { throw 'Fixture compilation failed' }
    $crt = if ($Configuration -eq 'Debug') { '/MDd','/D_ITERATOR_DEBUG_LEVEL=0','/Od','/RTC1' } else { '/MD','/O2','/DNDEBUG' }
    $parts = 'metadata/cli_image','metadata/cli_pe','metadata/cli_tables','metadata/cli_signature',
        'types/binding','types/instantiation','loader/framework_input'
    $sources = $parts | ForEach-Object { "$src/$_.cpp" }
    & cl.exe /nologo /EHsc /utf-8 /std:c++17 /W4 /WX @crt "/I$src" /MP2 @sources `
        "$PSScriptRoot/check.cpp" /Fe:check.exe /link bcrypt.lib 2>&1 | Tee-Object build.log
    if ($LASTEXITCODE) { throw 'Native compilation failed' }
    $inputs = @($sources) + @($PSCommandPath,"$PSScriptRoot/Entry.cs","$PSScriptRoot/check.cpp",
        "$src/metadata/cli_image.h","$src/types/instantiation.h",$csc,'Entry.dll','check.exe','Wide.cs')
    Get-FileHash -LiteralPath $inputs | Select-Object Hash,Path | Export-Csv -LiteralPath hashes.csv
    & ./check.exe 2>&1 | Tee-Object result.log
    if ($LASTEXITCODE) { throw 'Value binding check failed' }
} finally { Pop-Location }
