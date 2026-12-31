#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$Dotnet = 'dotnet',
    [switch]$Baseline
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/../framework/process.ps1"
# Use one real SDK consumer for both projections. The safe reference
# process never receives a case that attempts an invalid reinterpretation.
& "$PSScriptRoot/array_identity.ps1" @PSBoundParameters
$work = (Get-Item -LiteralPath $OutDir).FullName
$reference = "$work/reference"
$native = "$work/native"
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$framework = @('System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll',
    'System.Memory.dll','System.Threading.dll','System.Runtime.InteropServices.dll')
foreach ($file in $framework) {
    if (!(Test-Path "$native/$file")) { Copy-Item -LiteralPath "$fx/$file" -Destination $native }
}
Copy-Item -LiteralPath "$PSScriptRoot/ByteClearCases.cs" -Destination $reference
Invoke-FrameworkProcess $reference 'compile-bytes' $dn @("$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll",
    '-nologo','-noconfig','-nostdlib+','-langversion:14','-warnaserror+','-deterministic+','-optimize+',
    "-r:$ref/System.Runtime.dll","-r:$ref/System.Runtime.InteropServices.dll",
    '-target:library','-out:Clear.dll','ByteClearCases.cs')
Copy-Item -LiteralPath "$reference/Clear.dll" -Destination $native
$lengths = @(0,1,2,3,4,5,7,8,9,15,16,17,31,32,33,47,48,49,63,64,65,127,128,129,255,256,257,319,509,512,1023,1024,1025,2049)
$positive = @('Default','Struct','Wide','OnlyLarge') + @($lengths | ForEach-Object { "Bytes$_" })
$preparation = @('Read','Overwrite','HideReference','UnrelatedStore')
$failed = 0
foreach ($name in ($positive + $preparation)) {
    $request = @('Clear.dll','RawClear.Cases',$name)
    $key = "bytes-$name"
    $expected = ''
    if ($positive -contains $name) {
        Invoke-FrameworkProcess $reference $key $dn (@('Reference.dll') + $request)
        $expected = [IO.File]::ReadAllText("$reference/$key.stdout").Trim()
        if ($expected -cnotmatch '^-?[0-9]+$') { throw "Bad reference $name" }
    }
    try {
        Invoke-FrameworkProcess $native $key "$native/consumer.exe" ($request + $framework)
    } catch {
        $entry = Get-Content "$native/commands.jsonl" -Tail 1 | ConvertFrom-Json
        if ($entry.Name -cne $key -or $entry.ExitCode -ne 8 -or $entry.TimedOut) { throw }
    }
    $observed = [IO.File]::ReadAllText("$native/$key.stdout").Trim()
    $diagnostic = [IO.File]::ReadAllText("$native/$key.stderr").Trim()
    $valid = if ($positive -contains $name) {
        $expected -ceq $observed -and !$diagnostic
    } else {
        !$observed -and $diagnostic -cmatch '^status=8 stage=8 token=06[0-9a-f]{6} il=[0-9a-f]{8} effects=0 steps=0 Service use is not authorized$'
    }
    if (!$valid) { ++$failed }
    [pscustomobject]@{ Name=$name; Expected=$expected; Observed=$observed; Diagnostic=$diagnostic; Valid=$valid } |
        Export-Csv -LiteralPath "$work/bytes.csv" -Append
}
$paths = @("$reference/Clear.dll","$native/Clear.dll","$native/consumer.exe","$work/bytes.csv") +
    @($framework | ForEach-Object { "$native/$_" })
if (!$Baseline) {
    $cl = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
    $src = (Get-Item -LiteralPath "$PSScriptRoot/../../../src").FullName
    $lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
    $include = (Get-Item -LiteralPath "$Prefix/include").FullName
    $flags = if ($Configuration -eq 'Release') { '/MD','/O2','/DNDEBUG' } else { '/MDd','/Od','/RTC1' }
    Copy-Item -LiteralPath "$PSScriptRoot/byte_clear_test.cpp" -Destination $native
    Invoke-FrameworkProcess $native 'compile-bytes' $cl ($flags + @('/nologo','/W4','/WX','/utf-8','/EHsc',
        '/std:c++17','/D_ITERATOR_DEBUG_LEVEL=0','/I',$src,'/I',$include,'byte_clear_test.cpp',
        '/Fe:bytes.exe','/link',$lib,'bcrypt.lib'))
    Invoke-FrameworkProcess $native 'bytes' "$native/bytes.exe" @()
    $paths += "$native/bytes.exe"
}
Get-FileHash -LiteralPath $paths | Export-Csv -LiteralPath "$work/byte-hashes.csv"
Get-Content "$work/bytes.csv"
if (!$Baseline -and $failed) { throw "$failed byte clear cases failed" }
