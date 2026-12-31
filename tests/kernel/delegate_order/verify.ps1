#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet.exe',
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    [switch]$CheckCombine
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/../framework/process.ps1"
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh directory' }
$work = (New-Item -ItemType Directory $OutDir).FullName
$oracle = (New-Item -ItemType Directory "$work/expected").FullName
$source = (Get-Item "$PSScriptRoot/../../../src").FullName
$lib = (Get-Item "$Prefix/lib/novaclr.lib").FullName
$cl = (Get-Command cl.exe -CommandType Application).Source
$dn = (Get-Command $Dotnet -CommandType Application).Source
$sdk = Split-Path $dn
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$options = @("$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll",'-nologo','-noconfig','-nostdlib+',
             '-langversion:14','-deterministic+','-warnaserror+',"-r:$ref/System.Runtime.dll")
$options += if ($Configuration -eq 'Release') { '-optimize+' } else { '-optimize-' }
Invoke-FrameworkProcess $oracle 'cases' $dn ($options + @('-target:library','-out:Signals.dll',"$PSScriptRoot/Signals.cs"))
Invoke-FrameworkProcess $oracle 'compiler' $dn ($options + @('-target:exe','-out:Reference.dll',
    '-r:Signals.dll',"-r:$ref/System.Console.dll","$PSScriptRoot/Reference.cs"))
'{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"},"rollForward":"Disable"}}' |
    Set-Content -Encoding ascii "$oracle/Reference.runtimeconfig.json"
Invoke-FrameworkProcess $oracle 'microsoft' $dn @('Reference.dll')
$expected = [IO.File]::ReadAllLines("$oracle/microsoft.stdout")
if ($expected.Count -ne 14) { throw 'Wrong reference length' }
Copy-Item "$oracle/Signals.dll","$PSScriptRoot/order.cpp" -Destination $work
$flags = if ($Configuration -eq 'Release') { @('/MD','/O2') } else { @('/MDd','/Od','/D_ITERATOR_DEBUG_LEVEL=0') }
Invoke-FrameworkProcess $work 'compile' $cl ($flags + @('/nologo','/EHsc','/std:c++17','/utf-8','/W4','/WX',
    "/I$source",'order.cpp',$lib,'bcrypt.lib'))
foreach ($mode in 'normal','stress') {
    Invoke-FrameworkProcess $work $mode "$work/order.exe" @('Signals.dll',"$fx/System.Private.CoreLib.dll",
        "$fx/System.Runtime.dll",$mode)
    $actual = [IO.File]::ReadAllLines("$work/$mode.stdout")
    if ($actual.Count -ne $expected.Count - 1) { throw "Incomplete $mode" }
    for ($i = 0; $i -lt $actual.Count; ++$i) {
        if ($expected[$i] -cne $actual[$i]) { throw "$mode mismatch $($actual[$i]) / $($expected[$i])" }
    }
    Write-Host "$mode matched 13 Microsoft cases with VM-constructed list and open receiver"
}
Get-FileHash -LiteralPath "$work/Signals.dll","$oracle/Signals.dll","$fx/System.Private.CoreLib.dll",
    "$fx/System.Runtime.dll",$lib,"$work/order.exe","$work/normal.stdout","$work/stress.stdout",
    "$oracle/microsoft.stdout" | Export-Csv -LiteralPath "$work/hashes.csv"
if ($CheckCombine) {
    foreach ($mode in 'combine','combine-stress') {
        Invoke-FrameworkProcess $work $mode "$work/order.exe" @('Signals.dll',"$fx/System.Private.CoreLib.dll",
            "$fx/System.Runtime.dll",$mode)
        if ((Get-Content -Raw "$work/$mode.stdout").Trim() -cne $expected[13]) {
            throw "Original Delegate.Combine produced the wrong result for $mode"
        }
        Write-Host "$mode matched the original delegate combination and rejected altered operations"
    }
}
