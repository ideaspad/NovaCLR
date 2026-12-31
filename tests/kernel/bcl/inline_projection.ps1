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
Copy-Item -LiteralPath "$PSScriptRoot/InlineCases.cs" -Destination $reference
Invoke-FrameworkProcess $reference 'compile-inline' $dn @("$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll",
    '-nologo','-noconfig','-nostdlib+','-langversion:14','-warnaserror+','-deterministic+','-optimize+',
    "-r:$ref/System.Runtime.dll","-r:$ref/System.Runtime.InteropServices.dll",
    '-target:library','-out:Inline.dll','InlineCases.cs')
Copy-Item -LiteralPath "$reference/Inline.dll" -Destination $native
$positive = @('Aliases','Independent','Nested','Copy','Neighbors','Mutable','Immutable','Crop')
$preparation = @('TooLong','Mismatched','HideReference','MissingLayout')
$execution = @('Past')
$failed = 0
foreach ($name in ($positive + $preparation + $execution)) {
    $request = @('Inline.dll','Cells.Cases',$name)
    $key = "inline-$name"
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
        if ($entry.Name -cne $key -or ($entry.ExitCode -notin @(3,8)) -or $entry.TimedOut) { throw }
    }
    $observed = [IO.File]::ReadAllText("$native/$key.stdout").Trim()
    $diagnostic = [IO.File]::ReadAllText("$native/$key.stderr").Trim()
    $valid = if ($positive -contains $name) {
        $expected -ceq $observed -and !$diagnostic
    } elseif ($preparation -contains $name) {
        !$observed -and $diagnostic -cmatch '^status=8 stage=8 token=06[0-9a-f]{6} il=[0-9a-f]{8} effects=0 steps=0 (Unproven inline span extent|Expected exact inline array element)$'
    } else {
        !$observed -and $diagnostic -cmatch '^status=2 stage=9 token=06[0-9a-f]{6} il=[0-9a-f]{8} effects=3 steps=[1-9][0-9]* managed slot range exceeded$'
    }
    if (!$valid) { ++$failed }
    [pscustomobject]@{ Name=$name; Expected=$expected; Observed=$observed; Diagnostic=$diagnostic; Valid=$valid } |
        Export-Csv -LiteralPath "$work/inline.csv" -Append
}
$paths = @("$reference/Inline.dll","$native/Inline.dll","$native/consumer.exe","$work/inline.csv") +
    @($framework | ForEach-Object { "$native/$_" })
if (!$Baseline) {
    $cl = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
    $src = (Get-Item -LiteralPath "$PSScriptRoot/../../../src").FullName
    $lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
    $include = (Get-Item -LiteralPath "$Prefix/include").FullName
    $flags = if ($Configuration -eq 'Release') { '/MD','/O2','/DNDEBUG' } else { '/MDd','/Od','/RTC1' }
    Copy-Item -LiteralPath "$PSScriptRoot/inline_projection_test.cpp" -Destination $native
    Invoke-FrameworkProcess $native 'compile-inline' $cl ($flags + @('/nologo','/W4','/WX','/utf-8','/EHsc',
        '/std:c++17','/D_ITERATOR_DEBUG_LEVEL=0','/I',$src,'/I',$include,'inline_projection_test.cpp',
        '/Fe:inline.exe','/link',$lib,'bcrypt.lib'))
    Invoke-FrameworkProcess $native 'inline' "$native/inline.exe" @()
    $paths += "$native/inline.exe"
}
Get-FileHash -LiteralPath $paths | Export-Csv -LiteralPath "$work/inline-hashes.csv"
Get-Content "$work/inline.csv"
if (!$Baseline -and $failed) { throw "$failed inline projection cases failed" }
