#requires -Version 7.0
# Installed Windows x64 library only. The optional second .NET process
# witnesses the x86 field offsets and array strides independently.
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$Dotnet = 'dotnet',
    [string]$DotnetX86
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$root = Split-Path $dn
$fx = "$root/shared/Microsoft.NETCore.App/10.0.14"
$ref = "$root/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$sdk = (Resolve-Path $Prefix).Path
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$flags = @("$root/sdk/10.0.403/Roslyn/bincore/csc.dll", '-nologo', '-noconfig', '-nostdlib+',
           '-langversion:14', '-deterministic+', '-warnaserror+', '-optimize+', "-r:$ref/System.Runtime.dll")
$framework = @("$fx/System.Private.CoreLib.dll", "$fx/System.Runtime.dll", "$fx/System.Collections.dll")
$crt = if ($Configuration -eq 'Debug') { '/MDd' } else { '/MD' }
Push-Location $work
try {
    & $dn @flags -target:library -out:SequentialHierarchy.dll "$PSScriptRoot/SequentialHierarchy.cs"
    if ($LASTEXITCODE) { throw 'Cannot build sequential class fixture' }
    & $dn @flags -target:exe -out:Observe.dll -r:SequentialHierarchy.dll "-r:$ref/System.Console.dll" `
        "-r:$ref/System.Runtime.CompilerServices.Unsafe.dll" "$PSScriptRoot/SequentialObservation.cs"
    if ($LASTEXITCODE) { throw 'Cannot build field observer' }
    '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}' |
        Set-Content Observe.runtimeconfig.json -Encoding utf8NoBOM
    & $dn Observe.dll > x64.txt
    if ($LASTEXITCODE) { throw 'Microsoft x64 failed' }
    $rows = Get-Content x64.txt
    if ($rows.Count -ne 20 -or $rows[0] -ne 'class int 0 1 5 6 8 16 24 26' -or
        $rows[6] -ne 'class object 8 0 9 10 16 24 32 28' -or
        $rows[8] -ne 'nested object 32 32 0 8 1 8' -or
        $rows[10] -ne 'row native 24 24 0 8 16') { throw 'Unexpected x64 offsets or strides' }
    if ($DotnetX86) {
        & $DotnetX86 Observe.dll > x86.txt
        if ($LASTEXITCODE) { throw 'Microsoft x86 failed' }
        $narrow = Get-Content x86.txt
        if ($narrow.Count -ne 20 -or $narrow[0] -ne $rows[0] -or
            $narrow[6] -ne 'class object 4 0 5 6 8 16 24 20' -or
            $narrow[8] -ne 'nested object 20 20 0 4 1 12' -or
            $narrow[10] -ne 'row native 16 16 0 4 8') { throw 'Unexpected x86 offsets or strides' }
    }
    & cl /nologo /TC /std:c11 /utf-8 /W4 /WX $crt /DFRAMEWORK "/I$sdk/include" `
        "$PSScriptRoot/../coverage/csharp/host.c" /Fe:run.exe /link "$sdk/lib/novaclr.lib" bcrypt.lib
    if ($LASTEXITCODE) { throw 'Cannot link C11 consumer' }
    $rows[12..19] | ForEach-Object {
        $record = $_.Split(' ')
        "SequentialCases.Calls $($record[0]) $($record[1])"
    } | & ./run.exe SequentialHierarchy.dll @framework > actual.tsv
    if ($LASTEXITCODE) { throw 'NovaCLR host failed' }
    $actual = Get-Content actual.tsv
    if ($actual.Count -ne 8) { throw 'Incomplete observations' }
    for ($i = 0; $i -lt 8; ++$i) {
        $v = $actual[$i].Split("`t")
        $expected = $rows[12 + $i].Split(' ')
        if ($v[0] -cne "SequentialCases.Calls::$($expected[0])" -or $v[1] -ne $expected[1] -or
            $v[2] -ne 'invoke' -or $v[3] -ne '0' -or $v[4] -ne $expected[2]) {
            throw "Sequential class mismatch at record $i"
        }
    }
    Get-FileHash -LiteralPath (@('SequentialHierarchy.dll','Observe.dll','run.exe',"$sdk/lib/novaclr.lib") + $framework) |
        Export-Csv hashes.csv
    Write-Host 'Sequential hierarchy matched 8 Microsoft x64 observations through C11'
} finally {
    Pop-Location
}
