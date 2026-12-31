#requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][ValidateSet('Release','Debug')][string]$Configuration,
    [Parameter(Mandatory)][string]$OutDir,
    [Parameter(Mandatory)][string]$ArrayViewTest,
    [string]$Dotnet = 'dotnet'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/../framework/process.ps1"
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $dn
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$include = (Get-Item -LiteralPath "$Prefix/include").FullName
$lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
$cl = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
$trace = (Get-Item -LiteralPath $ArrayViewTest).FullName
$source = (Get-Item -LiteralPath "$PSScriptRoot/../coverage/csharp/host.c").FullName
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$reference = (New-Item -ItemType Directory -Path "$work/reference").FullName
$native = (New-Item -ItemType Directory -Path "$work/native").FullName
Copy-Item -LiteralPath "$PSScriptRoot/ArrayProbe.cs","$PSScriptRoot/ArrayLengthReference.cs" -Destination $reference
$opts = @($csc,'-nologo','-noconfig','-nostdlib+','-langversion:14','-optimize+','-deterministic+',
    '-warnaserror+',"-r:$ref/System.Runtime.dll")
Invoke-FrameworkProcess $reference 'compile-cases' $dn ($opts + @('-target:library','-out:ArrayProbe.dll','ArrayProbe.cs'))
Invoke-FrameworkProcess $reference 'compile-reference' $dn ($opts + @('-target:exe','-out:Oracle.dll',
    '-r:ArrayProbe.dll',"-r:$ref/System.Console.dll",'ArrayLengthReference.cs'))
'{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"},"rollForward":"Disable"}}' |
    Set-Content -LiteralPath "$reference/Oracle.runtimeconfig.json" -Encoding ascii
Invoke-FrameworkProcess $reference 'expected' $dn @('Oracle.dll')
$rows = @(Get-Content "$reference/expected.stdout")
if ($rows.Count -ne 56 -or ($rows | Sort-Object -Unique).Count -ne 56) { throw 'Missing requested case' }
Copy-Item -LiteralPath "$reference/ArrayProbe.dll" -Destination $native
$files = 'System.Private.CoreLib.dll','System.Runtime.dll'
foreach ($file in $files) { Copy-Item -LiteralPath "$fx/$file" -Destination $native }
$flags = if ($Configuration -eq 'Debug') { '/MDd','/Od','/RTC1' } else { '/MD','/O2','/DNDEBUG' }
Invoke-FrameworkProcess $native 'compile-host' $cl ($flags + @('/nologo','/TC','/std:c11','/utf-8','/W4',
    '/WX','/DFRAMEWORK',"/I$include",'/sourceDependencies','deps.json',$source,'/Fe:host.exe','/link',$lib,'bcrypt.lib'))
$rows | ForEach-Object { $a = $_.Split("`t"); $a[0].Replace('::',' ') + ' ' + $a[1] } |
    Set-Content -LiteralPath "$native/requests.txt" -Encoding ascii
Push-Location -LiteralPath $native
try {
    Get-Content requests.txt | & ./host.exe ArrayProbe.dll @files > observed.tsv 2> host.stderr
    if ($LASTEXITCODE) { throw 'C11 host run failed' }
    $actual = @(Get-Content observed.tsv)
    $inputs = @($files) + @($lib, "$include/novaclr/api.h", $source, $trace, $PSCommandPath, $csc,
        "$reference/ArrayProbe.cs", "$reference/ArrayLengthReference.cs", 'ArrayProbe.dll', "$reference/Oracle.dll",
        'requests.txt', "$reference/expected.stdout", 'host.exe', 'observed.tsv')
    Get-FileHash -LiteralPath $inputs | Select-Object Hash,Path | Export-Csv -LiteralPath inputs.csv
} finally {
    Pop-Location
}
if ($rows.Count -ne $actual.Count) { throw 'Incomplete transcript' }
for ($i = 0; $i -lt $rows.Count; $i++) {
    $e = $rows[$i].Split("`t")
    $a = $actual[$i].Split("`t")
    if ($a.Length -ne 15 -or $a[0] -cne $e[0] -or $a[1] -cne $e[1] -or
        $a[2] -cne 'invoke' -or $a[3] -cne '0' -or $a[4] -cne $e[2]) {
        throw "Mismatch at row $i. See $native/observed.tsv"
    }
}
Invoke-FrameworkProcess $native 'trace' $trace ($files + @('ArrayProbe.dll'))
Write-Output "Array reads and writes passed $($actual.Count) requests and driver checks in $Configuration"
