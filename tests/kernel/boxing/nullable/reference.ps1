#requires -Version 7.0
# Build original CIL and C# fixtures and run a separate .NET 10 reference.
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [string]$ProcessScript = "$PSScriptRoot/../../framework/process.ps1"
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
Copy-Item -LiteralPath "$PSScriptRoot/Mimic.cs" -Destination $managed
Copy-Item -LiteralPath "$PSScriptRoot/../Reference.cs","$PSScriptRoot/Methods.cs","$PSScriptRoot/Options.cs","$PSScriptRoot/BareEmit.cs" -Destination $managed
$options = @($csc,'-nologo','-noconfig','-nostdlib+','-langversion:14','-deterministic+','-warnaserror+',
    "-r:$ref/System.Runtime.dll")
Invoke-FrameworkProcess $managed 'compile-reference' $dn ($options + @('-target:exe','-optimize+','-out:Reference.dll',
    "-r:$ref/System.Console.dll","-r:$ref/System.Runtime.InteropServices.dll",'Reference.cs'))
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$managed/Reference.runtimeconfig.json" -Value $config -Encoding utf8NoBOM

Invoke-FrameworkProcess $managed 'compile-emit' $dn ($options + @('-target:exe','-optimize+','-out:BareEmit.dll',
    "-r:$ref/System.Collections.Immutable.dll","-r:$ref/System.Reflection.Metadata.dll",'BareEmit.cs'))
Set-Content -LiteralPath "$managed/BareEmit.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
Invoke-FrameworkProcess $managed 'emit' $dn @('BareEmit.dll')

Invoke-FrameworkProcess $managed 'compile-methods' $dn ($options + @('-target:exe','-optimize+','-out:Methods.dll',
    "-r:$ref/System.Console.dll",'Methods.cs'))
Set-Content -LiteralPath "$managed/Methods.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
Invoke-FrameworkProcess $managed 'methods' $dn @('Methods.dll')
Invoke-FrameworkProcess $managed 'compile-mimic' $dn ($options + @('-target:library','-optimize+',
    '-out:Mimic.dll','Mimic.cs'))
$fixtures = [ordered]@{
    bare = @('Bare.dll','Independent.Bare','Read','Empty','Detach','Wrong')
    mimic = @('Mimic.dll','Independent.Mimic','Impostor')
}
foreach ($variant in 'optimized','unoptimized') {
    $opt = if ($variant -eq 'optimized') { '-optimize+' } else { '-optimize-' }
    New-Item -ItemType Directory -Path "$managed/$variant" | Out-Null
    Invoke-FrameworkProcess $managed "compile-$variant" $dn ($options + @('-target:library',$opt,
        "-out:$variant/Options.dll",'Options.cs'))
    $fixtures[$variant] = @("$variant/Options.dll",'Independent.Options','Number','Missing','Present','Absent',
        'Wrong','WrongEnum','WrongUnderlying','Child','ChildNone','Copy','Enumeration','Generic','Sweep')
}
foreach ($name in $fixtures.Keys) {
    Invoke-FrameworkProcess $managed $name $dn (@('Reference.dll') + $fixtures[$name])
    $expected = [IO.File]::ReadAllLines("$managed/$name.stdout")
    if ($expected.Count -ne (($fixtures[$name].Length - 2) * 5)) { throw "Missing cases $name" }
    $checks = if ($name -eq 'bare') {
        'Read,41,41','Empty,41,1','Detach,41,41','Wrong,41,-702'
    } elseif ($name -eq 'mimic') {
        'Impostor,41,41'
    } else {
        'Number,41,41','Missing,41,41','Present,41,41','Absent,41,41','Wrong,41,-994',
        'WrongEnum,41,-982','WrongUnderlying,41,-983','Child,41,41','ChildNone,41,41','Copy,41,11',
        'Enumeration,41,41','Generic,41,41'
    }
    foreach ($check in $checks) {
        if ($expected -cnotcontains $check) { throw "Unexpected Microsoft result $check" }
    }
}
if ((Get-FileHash "$managed/optimized.stdout").Hash -ne (Get-FileHash "$managed/unoptimized.stdout").Hash) {
    throw 'C# optimization changed reference results'
}
return $fixtures
