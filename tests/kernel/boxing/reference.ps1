#requires -Version 7.0
# Build original CIL and C# fixtures and run a separate .NET 10 reference.
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [string]$ProcessScript = "$PSScriptRoot/../framework/process.ps1"
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. $ProcessScript
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$fx = Join-Path $sdk 'shared/Microsoft.NETCore.App/10.0.14'

$managed = $work
Copy-Item -LiteralPath "$PSScriptRoot/Reference.cs","$PSScriptRoot/Places.cs","$PSScriptRoot/BoxEmit.cs" -Destination $managed
$options = @($csc,'-nologo','-noconfig','-nostdlib+','-langversion:14','-deterministic+','-warnaserror+',
    "-r:$ref/System.Runtime.dll")
Invoke-FrameworkProcess $managed 'compile-reference' $dn ($options + @('-target:exe','-optimize+','-out:Reference.dll',
    "-r:$ref/System.Console.dll","-r:$ref/System.Runtime.InteropServices.dll",'Reference.cs'))
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$managed/Reference.runtimeconfig.json" -Value $config -Encoding utf8NoBOM

Invoke-FrameworkProcess $managed 'compile-emit' $dn ($options + @('-target:exe','-optimize+','-out:BoxEmit.dll',
    "-r:$ref/System.Collections.Immutable.dll","-r:$ref/System.Reflection.Metadata.dll",'BoxEmit.cs'))
Set-Content -LiteralPath "$managed/BoxEmit.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
Invoke-FrameworkProcess $managed 'emit' $dn @('BoxEmit.dll')
$fixtures = [ordered]@{boxes = @('Boxes.dll','Independent.Boxes','Owner','WriteBack','Nested','Copy','Null','Wrong','Sweep')}
foreach ($variant in 'optimized','unoptimized') {
    $opt = if ($variant -eq 'optimized') { '-optimize+' } else { '-optimize-' }
    New-Item -ItemType Directory -Path "$managed/$variant" | Out-Null
    Invoke-FrameworkProcess $managed "compile-$variant" $dn ($options + @('-target:library',$opt,
        "-out:$variant/Places.dll",'Places.cs'))
    $fixtures[$variant] = @("$variant/Places.dll",'Independent.Places','Separate','Same','Rooted','Composite',
        'Constructor','Covariant','Sweep')
    $fixtures["limits-$variant"] = @("$variant/Places.dll",'Independent.Limits','Readonly','PerThread','Escape')
}
foreach ($name in $fixtures.Keys) {
    Invoke-FrameworkProcess $managed $name $dn (@('Reference.dll') + $fixtures[$name])
    $expected = [IO.File]::ReadAllLines("$managed/$name.stdout")
    if ($expected.Count -ne (($fixtures[$name].Length - 2) * 5)) { throw "Missing cases $name" }
    $checks = if ($name -eq 'boxes') {
        'Owner,41,78','WriteBack,41,78','Nested,41,41','Copy,41,26','Null,41,-701','Wrong,41,-702'
    } elseif ($name.StartsWith('limits-')) {
        'Readonly,41,94','PerThread,41,41','Escape,41,41'
    } else {
        'Separate,41,166','Same,41,192','Rooted,41,164','Composite,41,41','Constructor,41,41','Covariant,41,7'
    }
    foreach ($check in $checks) {
        if ($expected -cnotcontains $check) { throw "Unexpected Microsoft result for $check" }
    }
}
foreach ($prefix in '','limits-') {
    if ((Get-FileHash "$managed/${prefix}optimized.stdout").Hash -ne
        (Get-FileHash "$managed/${prefix}unoptimized.stdout").Hash) {
        throw 'C# optimization changed reference results'
    }
}
return $fixtures
