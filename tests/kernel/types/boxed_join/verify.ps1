#requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Install,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release'
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$src = (Get-Item -LiteralPath $Source).FullName
$lib = (Get-Item -LiteralPath "$Install/lib/novaclr.lib").FullName
$net = Split-Path $dn
$fx = "$net/shared/Microsoft.NETCore.App/10.0.14"
$csc = "$net/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$net/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$opts = '-nologo','-noconfig','-nostdlib+','-langversion:14','-optimize+','-deterministic+','-warnaserror+',
        "-r:$ref/System.Runtime.dll"
$crt = if ($Configuration -eq 'Debug') { '/MDd','/D_ITERATOR_DEBUG_LEVEL=0','/Od' } else { '/MD','/O2' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
Push-Location $work
try {
    & $dn $csc @opts -target:library -out:Boxes.dll "$PSScriptRoot/Boxes.cs"
    if ($LASTEXITCODE) { throw 'Fixture failed' }
    & $dn $csc @opts -target:exe -out:Reference.dll -r:Boxes.dll "$PSScriptRoot/Reference.cs"
    if ($LASTEXITCODE) { throw 'Reference build failed' }
    '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"},"rollForward":"Disable"}}' |
        Set-Content Reference.runtimeconfig.json -Encoding ascii
    & $dn ./Reference.dll
    if ($LASTEXITCODE) { throw 'Reference failed' }
    $files = 'System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll'
    foreach ($dll in $files) { Copy-Item -LiteralPath "$fx/$dll" -Destination . }
    & cl.exe /nologo /EHsc /utf-8 /std:c++17 /W4 /WX @crt "/I$PSScriptRoot/../../../../src" "/I$src/src" "/I$src/src/types" "$PSScriptRoot/probe.cpp" /Fe:probe.exe /link $lib bcrypt.lib
    if ($LASTEXITCODE) { throw 'Probe build failed' }
    & ./probe.exe | Tee-Object -FilePath report.txt
    if ($LASTEXITCODE) { throw 'Probe failed' }
    $inputs = @(Get-ChildItem -File $PSScriptRoot | ForEach-Object FullName) + @(Get-ChildItem -Name *.dll) +
        @($lib,$csc,'probe.exe','expected.tsv','report.txt',"$PSScriptRoot/../../../../src/types/stack_reference.h")
    Get-FileHash -LiteralPath $inputs | Select-Object Path,Hash | Export-Csv -LiteralPath hashes.csv
} finally { Pop-Location }

