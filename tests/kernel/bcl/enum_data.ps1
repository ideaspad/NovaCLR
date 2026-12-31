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
Copy-Item -LiteralPath "$PSScriptRoot/EnumCases.cs" -Destination $reference
Invoke-FrameworkProcess $reference 'compile-enum' $dn @("$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll",
    '-nologo','-noconfig','-nostdlib+','-langversion:14','-warnaserror+','-deterministic+','-optimize+',
    "-r:$ref/System.Runtime.dll","-r:$ref/System.Runtime.InteropServices.dll",
    '-target:library','-out:EnumBoxes.dll','EnumCases.cs')
Copy-Item -LiteralPath "$reference/EnumBoxes.dll" -Destination $native
$positive = @(
    'Equal0','Different0','Equal1','Different1','Equal2','Different2','Equal3','Different3',
    'Equal4','Different4','Equal5','Different5','Equal6','Different6','Equal7','Different7',
    'Contains0','Missing0','Contains1','Missing1','Contains2','Missing2','Contains3','Missing3',
    'Contains4','Missing4','Contains5','Missing5','Contains6','Missing6','Contains7','Missing7',
    'EmptyMask','NullableEmpty','NullablePresent','NullableFlag','Flag',
    'Identity','Unrelated','DifferentEnum','PeerType','Null','UnboxedInteger')
$preparation = @('Fabricated','OtherBox','Forced')
$failed = 0
foreach ($name in ($positive + $preparation)) {
    $request = @('EnumBoxes.dll','EnumBoxes.Cases',$name)
    $key = "enum-$name"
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
        Export-Csv -LiteralPath "$work/enum.csv" -Append
}
$paths = @("$reference/EnumBoxes.dll","$native/EnumBoxes.dll","$native/consumer.exe","$work/enum.csv") +
    @($framework | ForEach-Object { "$native/$_" })
if (!$Baseline) {
    $cl = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
    $src = (Get-Item -LiteralPath "$PSScriptRoot/../../../src").FullName
    $lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
    $include = (Get-Item -LiteralPath "$Prefix/include").FullName
    $flags = if ($Configuration -eq 'Release') { '/MD','/O2','/DNDEBUG' } else { '/MDd','/Od','/RTC1' }
    Copy-Item -LiteralPath "$PSScriptRoot/enum_data_test.cpp" -Destination $native
    Invoke-FrameworkProcess $native 'compile-enum' $cl ($flags + @('/nologo','/W4','/WX','/utf-8','/EHsc',
        '/std:c++17','/D_ITERATOR_DEBUG_LEVEL=0','/I',$src,'/I',$include,'enum_data_test.cpp',
        '/Fe:enum.exe','/link',$lib,'bcrypt.lib'))
    Invoke-FrameworkProcess $native 'enum' "$native/enum.exe" @()
    $paths += "$native/enum.exe"
}
Get-FileHash -LiteralPath $paths | Export-Csv -LiteralPath "$work/enum-hashes.csv"
Get-Content "$work/enum.csv"
if (!$Baseline -and $failed) { throw "$failed enum data cases failed" }
