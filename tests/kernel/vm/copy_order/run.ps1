#requires -Version 7.0
# Independent Assignment extension. All cases must match for aggregate success.
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [switch]$Unoptimized
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new evidence directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $dn
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$framework = @('System.Private.CoreLib', 'System.Runtime', 'System.Collections') |
    ForEach-Object { "$fx/$_.dll" }
if ((Get-FileHash -LiteralPath $framework[0]).Hash -ne '69D56E12535D3A8F2F8F89AC8F97577E6DC788D26F2E7B69BE8FB5F6FF17FF28') {
    throw 'Unexpected framework identity'
}
$sourceRoot = (Get-Item -LiteralPath $Source).FullName
$prefixRoot = (Get-Item -LiteralPath $Prefix).FullName
$consumer = "$sourceRoot/tests/kernel/coverage/csharp/host.c"
$library = "$prefixRoot/lib/novaclr.lib"
$include = "$prefixRoot/include"
$compiler = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
$opt = if ($Unoptimized) { '-optimize-' } else { '-optimize+' }
$common = @('-nologo', '-warnaserror+', '-nostdlib+', '-noconfig', '-deterministic+', '-langversion:14',
            $opt, "-r:$ref/System.Runtime.dll")
$native = @('/nologo', '/utf-8', '/W4', '/WX')
if ($Configuration -eq 'Debug') { $native += '/MDd','/Od','/RTC1','/D_ITERATOR_DEBUG_LEVEL=0' }
else { $native += '/MD','/O2','/DNDEBUG' }

Push-Location $work
try {
    & $dn $csc @common -target:library -out:Copies.dll "$PSScriptRoot/Copies.cs"
    if ($LASTEXITCODE) { throw 'Copy fixture compilation failed' }
    & $dn $csc @common -target:exe -out:Reference.dll -r:Copies.dll "-r:$ref/System.Console.dll" "$PSScriptRoot/Reference.cs"
    if ($LASTEXITCODE) { throw 'Reference compilation failed' }
    $options = @{ runtimeOptions = @{ tfm='net10.0'; rollForward='Disable'
        framework=@{ name='Microsoft.NETCore.App'; version='10.0.14' } } }
    $options | ConvertTo-Json -Depth 3 | Set-Content Reference.runtimeconfig.json -Encoding utf8NoBOM
    & $dn Reference.dll > reference.txt
    if ($LASTEXITCODE) { throw 'Reference execution or hand calculation failed' }
    $samples = @(Get-Content reference.txt | ForEach-Object {
        $name,$argument,$expected = $_.Split(' ')
        [pscustomobject]@{ Method=$name; Argument=$argument; Expected=$expected }
    })
    if ($samples.Count -ne 63) { throw 'Incomplete reference' }
    & $compiler @native /TC /std:c11 /DFRAMEWORK "/I$include" $consumer /Fe:client.exe /link $library bcrypt.lib
    if ($LASTEXITCODE) { throw 'Consumer compilation failed' }
    $samples | ForEach-Object { "TransferOrder.Copies $($_.Method) $($_.Argument)" } |
        Set-Content requests.txt -Encoding ascii
    Get-Content requests.txt | & ./client.exe Copies.dll @framework > results.tsv 2> client.err
    if ($LASTEXITCODE) { throw 'Consumer process failed' }
    $paths = @($PSCommandPath,"$PSScriptRoot/Copies.cs","$PSScriptRoot/Reference.cs",$dn,$csc,
        "$ref/System.Console.dll","$ref/System.Runtime.dll",$library,"$include/novaclr/api.h",$compiler,$consumer,
        'Copies.dll','Reference.dll','Reference.runtimeconfig.json','reference.txt','requests.txt',
        'client.exe','results.tsv','client.err') + $framework
    Get-FileHash -LiteralPath $paths | Export-Csv -LiteralPath hashes.csv
    $rows = @(Get-Content results.tsv)
    if ($rows.Count -ne $samples.Count) { throw 'Incomplete result set' }
    $results = for ($i=0; $i -lt $samples.Count; ++$i) {
        $r = $samples[$i]
        $expect = @("TransferOrder.Copies::$($r.Method)",$r.Argument,'invoke','0',$r.Expected,
                    '0','0','0','0','0','0','0','0','','') -join "`t"
        $fields = $rows[$i].Split("`t")
        [pscustomobject]@{
            Method=$r.Method; Argument=$r.Argument; Expected=$r.Expected; Match=($expect -ceq $rows[$i])
            Actual=$fields[4]; Phase=$fields[5]; Token=('{0:x8}' -f [uint32]$fields[6])
            Offset=('{0:x4}' -f [uint32]$fields[7]); Steps=$fields[9]; Effects=$fields[10]
            Diagnostic=$fields[13]
        }
    }
    $results | Export-Csv -LiteralPath checked.csv
    $results | Group-Object Method,Match,Token,Offset | ForEach-Object { "$($_.Count) $($_.Name)" }
    $passed = @($results | Where-Object Match).Count
    "Default C11 $Configuration $opt matched $passed/$($samples.Count)"
    if ($passed -ne $samples.Count) { throw 'Copy behavior does not match the independent runtime' }
} finally {
    Pop-Location
}
