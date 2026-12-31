#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$Library,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet.exe',
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release'
)

$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/../framework/process.ps1"
if (Test-Path -LiteralPath $OutDir) { throw 'Expected a fresh directory' }
$work = (New-Item -ItemType Directory $OutDir).FullName
$source = (Get-Item "$PSScriptRoot/../../../src").FullName
$lib = (Get-Item $Library).FullName
$cl = (Get-Command cl.exe -CommandType Application).Source
$dn = (Get-Command $Dotnet -CommandType Application).Source
$sdk = Split-Path $dn
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$options = @("$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll",'-nologo','-noconfig','-nostdlib+',
             '-langversion:14','-deterministic+','-warnaserror+',"-r:$ref/System.Runtime.dll")
$flags = if ($Configuration -eq 'Release') { @('/MD','/O2') } else { @('/MDd','/Od','/D_ITERATOR_DEBUG_LEVEL=0') }
Copy-Item "$PSScriptRoot/observe.cpp" -Destination $work
Invoke-FrameworkProcess $work 'compile' $cl ($flags + @('/nologo','/EHsc','/std:c++17','/utf-8','/W4','/WX',
    "/I$source",'observe.cpp',$lib,'bcrypt.lib'))

foreach ($optimize in '+','-') {
    $oracle = (New-Item -ItemType Directory "$work/expected$optimize").FullName
    Invoke-FrameworkProcess $oracle 'cases' $dn ($options + @("-optimize$optimize",'-target:library',
        '-out:Inputs.dll',"$PSScriptRoot/Inputs.cs"))
    Invoke-FrameworkProcess $oracle 'compiler' $dn ($options + @('-target:exe','-out:Oracle.dll',
        '-r:Inputs.dll',"-r:$ref/System.Console.dll","$PSScriptRoot/Oracle.cs"))
    '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"},"rollForward":"Disable"}}' |
        Set-Content -Encoding ascii "$oracle/Oracle.runtimeconfig.json"
    Invoke-FrameworkProcess $oracle 'microsoft' $dn @('Oracle.dll')
    $expected = [IO.File]::ReadAllLines("$oracle/microsoft.stdout")
    if ($expected.Count -ne 13) { throw 'Wrong reference length' }

    $dll = "Inputs$optimize.dll"
    Copy-Item "$oracle/Inputs.dll" -Destination "$work/$dll"
    foreach ($order in 'forward','reverse') {
        foreach ($mode in 'normal','stress') {
            $name = "$order-$mode$optimize"
            Invoke-FrameworkProcess $work $name "$work/observe.exe" @($dll,$fx,$order,$mode)
            $actual = [IO.File]::ReadAllLines("$work/$name.stdout")
            if ($actual.Count -ne $expected.Count) { throw "Incomplete $name" }
            for ($i = 0; $i -lt $expected.Count; ++$i) {
                if ($actual[$i] -cne $expected[$i]) {
                    throw "Mismatch $name on $i, got $($actual[$i]), expected $($expected[$i])"
                }
            }
            Write-Host "$name matched 13 Microsoft results and three cold budget sweeps"
        }
    }
}
