#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [string]$NativeSource = "$PSScriptRoot/../targets/callback/reference.c",
    [string]$Compiler = 'cl.exe'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/../framework/process.ps1"
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$cl = (Get-Command $Compiler -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
Copy-Item -LiteralPath "$PSScriptRoot/Values.cs","$PSScriptRoot/Reference.cs" -Destination $work
Copy-Item -LiteralPath $NativeSource -Destination "$work/reference.c"
$options = @($csc,'-nologo','-noconfig','-nostdlib+','-langversion:14','-deterministic+','-warnaserror+',
    '-optimize+',"-r:$ref/System.Runtime.dll","-r:$ref/System.Runtime.InteropServices.dll")
Invoke-FrameworkProcess $work 'compile-cases' $dn ($options + @('-target:library','-out:Values.dll','Values.cs'))
Invoke-FrameworkProcess $work 'compile-reference' $dn ($options + @('-target:exe','-out:Reference.dll',
    "-r:$ref/System.Console.dll",'-r:Values.dll','Reference.cs'))
Invoke-FrameworkProcess $work 'compile-native' $cl @('/nologo','/TC','/std:c11','/W4','/WX','/O2','/LD',
    'reference.c','/link','/OUT:NCR_HOST.dll')
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$work/Reference.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
Invoke-FrameworkProcess $work 'reference' $dn @('Reference.dll')
$rows = [IO.File]::ReadAllLines("$work/reference.stdout")
if ($rows.Count -ne 14 -or $rows[0] -cnotmatch '^Map,(06[0-9A-F]{6})$') { throw 'Incomplete reference' }
Set-Content -LiteralPath "$work/token.txt" -Value $Matches[1] -Encoding ascii
Get-FileHash -LiteralPath "$work/Values.dll","$work/Reference.dll","$work/NCR_HOST.dll","$work/reference.stdout" |
    Select-Object Hash, @{ Name='File'; Expression={ [IO.Path]::GetFileName($_.Path) } } |
    Export-Csv -LiteralPath "$work/hashes.csv"
