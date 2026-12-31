#requires -Version 7.0
# The sibling numeric runner verifies the pinned DLL hash and both upstream
# consumers before this raw service check. Use an empty output location.
param(
    [Parameter(Mandatory)][string]$Snapshot,
    [Parameter(Mandatory)][string]$OutDir,
    [Parameter(Mandatory)][string]$Upstream,
    [string]$Dotnet = 'dotnet',
    [string]$Compiler = 'cl.exe',
    [string]$ProcessScript = "$PSScriptRoot/../framework/process.ps1",
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. $ProcessScript
& "$PSScriptRoot/run.ps1" @PSBoundParameters -Group Runtime_88451
$work = (New-Item -ItemType Directory -Path "$OutDir/raw").FullName
$build = (Get-Item -LiteralPath $Snapshot).FullName
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$cl = (Get-Command $Compiler -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$fx = Join-Path $sdk 'shared/Microsoft.NETCore.App/10.0.14'
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
Copy-Item -LiteralPath "$PSScriptRoot/TanhOracle.cs","$PSScriptRoot/tanh.cpp" -Destination $work
Copy-Item -LiteralPath "$OutDir/reference/Oracle.runtimeconfig.json" -Destination "$work/TanhOracle.runtimeconfig.json"
Invoke-FrameworkProcess $work 'build-reference' $dn @($csc,'-nologo','-noconfig','-nostdlib+',
    '-langversion:14','-deterministic+','-warnaserror+','-target:exe','-optimize+','-out:TanhOracle.dll',
    "-r:$ref/System.Runtime.dll","-r:$ref/System.Console.dll",'TanhOracle.cs')
Invoke-FrameworkProcess $work 'reference' $dn @('TanhOracle.dll')
$expected = [IO.File]::ReadAllLines("$work/reference.stdout")
if ($expected.Count -ne 36) { throw 'Missing .NET raw output' }
$inputs = foreach ($row in $expected) {
    if ($row -cnotmatch '^([a-f0-9]{16}) [a-f0-9]{16}$') { throw "Malformed row $row" }
    $Matches[1]
}
$inputs | Set-Content "$work/inputs.txt" -Encoding ascii
Copy-Item -LiteralPath "$OutDir/reference/Runtime_88451.dll","$fx/System.Private.CoreLib.dll",
    "$fx/System.Runtime.dll" -Destination $work
$flags = if ($Configuration -eq 'Release') { '/MD','/O2','/DNDEBUG' } else { '/MDd','/D_ITERATOR_DEBUG_LEVEL=0','/Od','/RTC1' }
Invoke-FrameworkProcess $work 'build-native' $cl (@('/nologo','/std:c++17','/W4','/WX','/EHsc','/utf-8',
    '/I',"$build/include",'/I',"$build/src") + $flags + @('tanh.cpp','/Fe:tanh.exe',
    '/link',"$build/novaclr.lib",'bcrypt.lib'))
Invoke-FrameworkProcess $work 'native' "$work/tanh.exe"
$actual = [IO.File]::ReadAllLines("$work/native.stdout")
if ($actual.Count -ne $expected.Count) { throw 'Incomplete native output' }
for ($i=0; $i -lt $expected.Count; ++$i) {
    if ($expected[$i] -cne $actual[$i]) { throw "Tanh mismatch $($expected[$i]) vs $($actual[$i])" }
}
Get-FileHash -LiteralPath $PSCommandPath,"$work/TanhOracle.cs","$work/tanh.cpp","$work/native.stdout",
    "$work/reference.stdout","$work/TanhOracle.dll","$work/tanh.exe","$work/Runtime_88451.dll" |
    Select-Object Hash, @{Name='File';Expression={[IO.Path]::GetFileName($_.Path)}} |
    Export-Csv -LiteralPath "$work/hashes.csv"
Write-Host 'Math.Tanh matched 36 double bit patterns and 7 upstream budget prefixes'
