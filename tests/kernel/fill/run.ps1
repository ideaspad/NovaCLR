#requires -Version 7.0
# Independent K09 extension. Supply the exact source snapshot of the installed library.
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$SourceRoot,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [ValidateSet('Default','R9C2')][string]$Profile = 'Default',
    [string]$Dotnet = 'dotnet',
    [string]$Compiler = 'cl.exe'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/../framework/process.ps1"
if (Test-Path -LiteralPath $OutDir) { throw 'Choose a fresh evidence directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$cl = (Get-Command $Compiler -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$fx = Join-Path $sdk 'shared/Microsoft.NETCore.App/10.0.14'
$header = (Get-Item -LiteralPath "$Prefix/include/novaclr/api.h").FullName
$lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
$include = Split-Path -Parent (Split-Path -Parent $header)
$src = (Get-Item -LiteralPath "$SourceRoot/src").FullName
$libraryHash = (Get-FileHash -LiteralPath $lib).Hash
foreach ($name in 'FillCases.cs','Oracle.cs','trace.cpp','../novel/novel.c') {
    Copy-Item -LiteralPath "$PSScriptRoot/$name" -Destination $work
}
$options = @($csc,'-nologo','-noconfig','-nostdlib+','-langversion:14','-optimize+',
    '-deterministic+','-warnaserror+',"-r:$ref/System.Runtime.dll")
Invoke-FrameworkProcess $work 'fixture' $dn ($options + @("-r:platform=$ref/System.Runtime.dll",
    '-target:library','-out:FillCases.dll','FillCases.cs'))
Invoke-FrameworkProcess $work 'oracle' $dn ($options + @('-target:exe','-out:Oracle.dll',
    '-r:FillCases.dll',"-r:$ref/System.Console.dll",'Oracle.cs'))
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$work/Oracle.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
$assemblyHash = (Get-FileHash -LiteralPath "$work/FillCases.dll").Hash
Invoke-FrameworkProcess $work 'microsoft' $dn @('./Oracle.dll')
$rows = @(Import-Csv -LiteralPath "$work/microsoft.stdout")
$methods = @('Nested','AtEnd','Empty','Zero','BadStart','BadCount','Covariant','Exact','Mismatch','Shadow')
if ($rows.Count -ne 3 * $methods.Count) { throw 'Incomplete Microsoft reference' }
$framework = @{
    'System.Private.CoreLib.dll' = '69D56E12535D3A8F2F8F89AC8F97577E6DC788D26F2E7B69BE8FB5F6FF17FF28'
    'System.Runtime.dll' = 'D6B4189C8E9AFCE3629B27C902C198A54AD3A355EC8409D3880B3B68FB1CF445'
    'System.Collections.dll' = '78D429A901A73A09CDA6037BEFAA56B79BFA557000B2A69BA1C1210253C0B21D'
}
foreach ($name in $framework.Keys) {
    Copy-Item -LiteralPath "$fx/$name" -Destination $work
    if ((Get-FileHash -LiteralPath "$work/$name").Hash -ne $framework[$name]) { throw "Wrong input $name" }
}

# The installed C11 client sees the fixture identity and the inputs only.
Set-Content -LiteralPath "$work/fixture.h" -Encoding ascii -Value @(
    '#define NOVA_FIXTURE_DLL "FillCases.dll"', '#define NOVA_FIXTURE_TYPE "K09.Inputs"')
$flags = @('/nologo','/W4','/WX','/utf-8')
if ($Configuration -eq 'Debug') { $flags += '/MDd','/Od' }
else { $flags += '/MD','/O2','/DNDEBUG' }
if ($Profile -eq 'R9C2') { $flags += '/DNOVA_PROFILE_R9_C2' }
Invoke-FrameworkProcess $work 'consumer' $cl ($flags + @('/TC','/std:c11','/FIfixture.h',
    '/sourceDependencies','consumer.json','/I',$include,'novel.c','/Fe:consumer.exe','/link',$lib,'bcrypt.lib'))
$deps = (Get-Content -LiteralPath "$work/consumer.json" -Raw | ConvertFrom-Json).Data.Includes
if ($deps -notcontains $header) { throw 'Consumer missed installed header' }
if (@($deps | Where-Object { $_.StartsWith($src, [StringComparison]::OrdinalIgnoreCase) }).Count -ne 0) {
    throw 'Consumer included private source header'
}
$cpp = $flags
if ($Configuration -eq 'Debug') { $cpp += '/D_ITERATOR_DEBUG_LEVEL=0' }
Invoke-FrameworkProcess $work 'internal' $cl ($cpp + @('/std:c++17','/EHsc','/sourceDependencies',
    'internal.json','/I',$src,'/I',$include,'trace.cpp','/Fe:trace.exe','/link',$lib,'bcrypt.lib'))
$deps = (Get-Content -LiteralPath "$work/internal.json" -Raw | ConvertFrom-Json).Data.Includes
$project = @($deps | Where-Object { $_.StartsWith($src, [StringComparison]::OrdinalIgnoreCase) })
if ($project -notcontains (Join-Path $src 'runtime/call_driver.h')) { throw 'Trace missed internal headers' }
$files = @(Get-ChildItem -LiteralPath $work -File | Where-Object Extension -in '.dll','.exe','.cs','.cpp','.c','.h')
Get-FileHash -LiteralPath ($files.FullName + @($cl,$csc,$lib,$header,$PSCommandPath,
    "$PSScriptRoot/../framework/process.ps1","$work/Oracle.runtimeconfig.json","$work/microsoft.stdout") + $project) |
    Export-Csv -LiteralPath "$work/hashes.csv"

$results = foreach ($name in $methods) {
    $expected = @($rows | Where-Object method -CEQ $name)
    if ($expected.Count -ne 3 -or @($expected.input | Sort-Object -Unique).Count -ne 3) {
        throw "Wrong argument inventory for $name"
    }
    $lines = @('method,input,result') + @($expected | ForEach-Object { "$($_.method),$($_.input),$($_.result)" })
    foreach ($mode in 'abi','normal','stress') {
        $label = "$name-$mode"
        $exe = if ($mode -eq 'abi') { 'consumer.exe' } else { 'trace.exe' }
        $params = @($name)
        if ($mode -ne 'abi') { $params += $mode }
        $ok = $false
        try {
            Invoke-FrameworkProcess $work $label "$work/$exe" ($params + $expected.input)
            $actual = [IO.File]::ReadAllLines("$work/$label.stdout")
            if (($actual -join '|') -cne ($lines -join '|')) { throw "Mismatch $label" }
            $ok = $true
        } catch {
            Write-Warning $_.Exception.Message
        }
        [pscustomobject]@{ Method=$name; Mode=$mode; Matched=$ok; Inputs=$expected.Count }
    }
}
$results | Export-Csv -LiteralPath "$work/results.csv"
if ((Get-FileHash -LiteralPath $lib).Hash -ne $libraryHash -or
    (Get-FileHash -LiteralPath "$work/FillCases.dll").Hash -ne $assemblyHash) { throw 'Inputs changed' }
$failed = @($results | Where-Object { !$_.Matched })
if ($failed.Count) { throw "$($failed.Count) K09 method/mode groups failed. See $work" }
Write-Host "K09 $Configuration matched 30 independent inputs via C11 and normal/stress traces."
