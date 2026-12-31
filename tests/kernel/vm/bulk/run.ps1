#requires -Version 7.0
# M3/M4 default C11 results plus VM observations from the matching snapshot.
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Library,
    [Parameter(Mandatory)][string]$Framework,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$PublicInclude
)

$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $OutDir) { throw 'Choose a fresh evidence directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$fx = (Get-Item -LiteralPath $Framework).FullName
$root = (Get-Item -LiteralPath $Source).FullName
$lib = (Get-Item -LiteralPath $Library).FullName
$include = if ($PublicInclude) { (Get-Item -LiteralPath $PublicInclude).FullName } else { "$root/include" }
$hostSource = "$root/tests/kernel/coverage/csharp/host.c"
$sdk = Split-Path (Split-Path (Split-Path $fx))
$dotnet = "$sdk/dotnet.exe"
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$refs = Get-ChildItem "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0/*.dll" |
    ForEach-Object { '-r:' + $_.FullName }
$assemblies = 'System.Private.CoreLib','System.Runtime','System.Collections','System.Memory','System.Threading' |
    ForEach-Object { "$fx/$_.dll" }
$flags = @('-nologo','-noconfig','-nostdlib+','-langversion:14','-optimize+','-deterministic+')
$native = @('/nologo','/W4','/WX','/utf-8')
if ($Configuration -eq 'Debug') { $native += '/MDd','/Od','/RTC1','/D_ITERATOR_DEBUG_LEVEL=0' }
else { $native += '/MD','/O2','/DNDEBUG' }

Push-Location $work
try {
    & $dotnet $csc @flags -target:library -out:Cases.dll @refs "$PSScriptRoot/Cases.cs"
    if ($LASTEXITCODE) { throw 'Case assembly compilation failed' }
    & $dotnet $csc @flags -target:exe -out:Oracle.dll @refs -r:Cases.dll "$PSScriptRoot/Oracle.cs"
    if ($LASTEXITCODE) { throw 'Reference assembly compilation failed' }
    $options = @{ runtimeOptions = @{ tfm='net10.0'; rollForward='Disable'
        framework=@{ name='Microsoft.NETCore.App'; version='10.0.14' } } }
    $options | ConvertTo-Json -Depth 3 | Set-Content Oracle.runtimeconfig.json -Encoding utf8
    & $dotnet Oracle.dll > samples.txt
    if ($LASTEXITCODE) { throw 'Reference execution or hand computation failed' }
    & cl.exe @native /TC /std:c11 /DFRAMEWORK "/I$include" $hostSource /Fe:host.exe /link $lib bcrypt.lib
    if ($LASTEXITCODE) { throw 'C11 consumer compilation failed' }
    & cl.exe @native /std:c++17 /EHsc "/I$root/src" "/I$include" "$PSScriptRoot/bulk_test.cpp" $lib bcrypt.lib /Fe:bulk.exe
    if ($LASTEXITCODE) { throw 'VM fixture compilation failed' }
    $files = @($lib,$hostSource,"$include/novaclr/api.h",$PSCommandPath,"$PSScriptRoot/Cases.cs",
        "$PSScriptRoot/Oracle.cs","$PSScriptRoot/bulk_test.cpp","$PSScriptRoot/batch_audit.h",$dotnet,$csc,
        'Cases.dll','Oracle.dll','host.exe','bulk.exe','samples.txt') + $assemblies
    Get-FileHash -LiteralPath $files | Export-Csv hashes.csv

    $samples = @(Get-Content samples.txt | ForEach-Object {
        $method,$inputValue,$expected = $_.Split(' ')
        [pscustomobject]@{ Method=$method; Input=$inputValue; Expected=$expected }
    })
    $samples | ForEach-Object { "Transit.Cases $($_.Method) $($_.Input)" } | Set-Content requests.txt -Encoding ascii
    Get-Content requests.txt | & ./host.exe Cases.dll @assemblies > c11.tsv 2> c11.err
    $hostStatus = $LASTEXITCODE
    & ./bulk.exe Cases.dll $fx samples.txt > observation.txt 2> observation.err
    $vmStatus = $LASTEXITCODE

    $records = @(Get-Content c11.tsv)
    $matched = 0
    for ($i = 0; $i -lt $samples.Count; ++$i) {
        $test = $samples[$i]
        $expected = @("Transit.Cases::$($test.Method)",$test.Input,'invoke','0',$test.Expected,
                      '0','0','0','0','0','0','0','0','','') -join "`t"
        if ($i -lt $records.Count -and $records[$i] -ceq $expected) { ++$matched }
        else { Write-Output "C11 mismatch $($test.Method) $($test.Input)" }
    }
    $observations = @(Get-Content observation.txt)
    $expectedCount = 2 * $samples.Count
    Write-Output "Configuration=$Configuration C11=$matched/$($samples.Count) VM rows=$($observations.Count)/$expectedCount VM exit=$vmStatus"
    if ($hostStatus -or $vmStatus -or $records.Count -ne $samples.Count -or
            $matched -ne $samples.Count -or $observations.Count -ne $expectedCount) {
        Get-Content c11.err,observation.err
        throw 'Unexpected M3/M4 result, managed trace or collection'
    }
} finally {
    Pop-Location
}
