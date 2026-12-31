#requires -Version 7.0
# Pair this independent CLI run with the kernel.layout field and root checks.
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
    & $dn @flags -target:library -out:Inherited.dll "$PSScriptRoot/Inherited.cs"
    if ($LASTEXITCODE) { throw 'Cannot build inherited field fixture' }
    & $dn @flags -target:exe -out:Observe.dll -r:Inherited.dll "-r:$ref/System.Console.dll" `
        "-r:$ref/System.Runtime.CompilerServices.Unsafe.dll" "$PSScriptRoot/InheritedReference.cs"
    if ($LASTEXITCODE) { throw 'Cannot build field observer' }
    '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}' |
        Set-Content Observe.runtimeconfig.json -Encoding utf8NoBOM
    & $dn Observe.dll > x64.txt
    if ($LASTEXITCODE) { throw 'Microsoft x64 failed' }
    $rows = Get-Content x64.txt
    $offsets = @('Header 8 0', 'Record 16 32 12 10 9 40 48 24', 'Leaf 88 80 72', 'Tail 48 56 64',
                 'Small 24 16', 'ByteRun 16 9 10 11 12 13 14 15 24', 'Container 16 10 9 16',
                 'SequentialChild 8', 'WideChild 16 8 24')
    if ($rows.Count -ne 19 -or ($rows[0..8] -join '|') -ne ($offsets -join '|')) {
        throw 'Check independent x64 offsets against kernel.layout'
    }
    if ($DotnetX86) {
        & $DotnetX86 Observe.dll > x86.txt
        if ($LASTEXITCODE) { throw 'Microsoft x86 failed' }
        $narrow = Get-Content x86.txt
        if ($narrow.Count -ne 19 -or $narrow[0] -ne 'Header 4 0' -or
            $narrow[8] -ne 'WideChild 8 16 20') { throw 'Missing x86 alignment counterexample' }
    }
    & cl /nologo /TC /std:c11 /utf-8 /W4 /WX $crt /DFRAMEWORK "/I$sdk/include" `
        "$PSScriptRoot/../coverage/csharp/host.c" /Fe:run.exe /link "$sdk/lib/novaclr.lib" bcrypt.lib
    if ($LASTEXITCODE) { throw 'Cannot link C11 consumer' }
    $rows[9..18] | ForEach-Object {
        $record = $_.Split(' ')
        "Width.Work $($record[0]) $($record[1])"
    } | & ./run.exe Inherited.dll @framework > actual.tsv
    if ($LASTEXITCODE) { throw 'NovaCLR host failed' }
    $actual = Get-Content actual.tsv
    if ($actual.Count -ne 10) { throw 'Incomplete observations' }
    for ($i = 0; $i -lt 10; ++$i) {
        $v = $actual[$i].Split("`t")
        $expected = $rows[9 + $i].Split(' ')
        if ($v[0] -cne "Width.Work::$($expected[0])" -or $v[1] -ne $expected[1] -or
            $v[2] -ne 'invoke' -or $v[3] -ne '0' -or $v[4] -ne $expected[2]) {
            throw "Inherited round-trip mismatch at record $i"
        }
    }
    Get-FileHash -LiteralPath (@('Inherited.dll','Observe.dll','run.exe',"$sdk/lib/novaclr.lib") + $framework) |
        Export-Csv hashes.csv
    Write-Host 'Inherited fields matched 10 Microsoft x64 observations through C11'
} finally {
    Pop-Location
}
