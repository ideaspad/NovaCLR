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
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$reference = (New-Item -ItemType Directory -Path "$work/reference").FullName
$native = (New-Item -ItemType Directory -Path "$work/native").FullName
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$cl = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
$include = (Get-Item -LiteralPath "$Prefix/include").FullName
Copy-Item -LiteralPath "$PSScriptRoot/ArrayIdentityCases.cs","$PSScriptRoot/../inventory/Reference.cs" -Destination $reference
$opts = @($csc,'-nologo','-noconfig','-nostdlib+','-langversion:14','-deterministic+','-warnaserror+',
    '-optimize+',"-r:$ref/System.Runtime.dll")
Invoke-FrameworkProcess $reference 'compile-cases' $dn ($opts + @('-target:library','-out:Cases.dll','ArrayIdentityCases.cs'))
Invoke-FrameworkProcess $reference 'compile-reference' $dn ($opts + @('-target:exe','-out:Reference.dll',
    "-r:$ref/System.Console.dll",'Reference.cs'))
'{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}' |
    Set-Content "$reference/Reference.runtimeconfig.json" -Encoding utf8NoBOM
Copy-Item -LiteralPath "$reference/Cases.dll","$PSScriptRoot/../inventory/upstream.c" -Destination $native
$framework = @('System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll')
foreach ($file in $framework) { Copy-Item -LiteralPath "$fx/$file" -Destination $native }
$flags = if ($Configuration -eq 'Release') { '/MD','/O2','/DNDEBUG' } else { '/MDd','/Od','/RTC1' }
Invoke-FrameworkProcess $native 'compile' $cl ($flags + @('/nologo','/W4','/WX','/utf-8','/TC','/std:c11',
    '/I',$include,'upstream.c','/Fe:consumer.exe','/link',$lib,'bcrypt.lib'))
$positive = @('Field','Returned','Generic','Erased','Null','Empty','References','Nested','Ordinary','Multiple')
$negative = @('Signedness','HideRoots','InventRoots','Covariance','Scalar','WrongAtRuntime')
$failed = 0
foreach ($name in ($positive + $negative)) {
    $request = @('Cases.dll','UserArrays.Cases',$name)
    $expected = ''
    # Unchecked invalid reinterpretation is never requested from the reference process.
    if ($positive -contains $name) {
        Invoke-FrameworkProcess $reference $name $dn (@('Reference.dll') + $request)
        $expected = [IO.File]::ReadAllText("$reference/$name.stdout").Trim()
        if ($expected -cnotmatch '^-?[0-9]+$') { throw "Bad reference $name" }
    }
    try {
        Invoke-FrameworkProcess $native $name "$native/consumer.exe" ($request + $framework)
    } catch {
        $entry = Get-Content "$native/commands.jsonl" -Tail 1 | ConvertFrom-Json
        if ($entry.Name -cne $name -or $entry.ExitCode -ne 8 -or $entry.TimedOut) { throw }
    }
    $observed = [IO.File]::ReadAllText("$native/$name.stdout").Trim()
    $diagnostic = [IO.File]::ReadAllText("$native/$name.stderr").Trim()
    $valid = if ($positive -contains $name) {
        $expected -ceq $observed -and !$diagnostic
    } elseif ($name -eq 'WrongAtRuntime') {
        !$observed -and $diagnostic -cmatch '^status=8 stage=9 token=06[0-9a-f]{6} il=[0-9a-f]{8} effects=3 steps=[1-9][0-9]* Array identity does not match the live vector$'
    } else {
        !$observed -and $diagnostic -cmatch '^status=8 stage=8 token=06[0-9a-f]{6} il=[0-9a-f]{8} effects=0 steps=0 ' -and
            (($name -eq 'Scalar' -and $diagnostic.EndsWith('Service use is not authorized')) -or
            ($name -ne 'Scalar' -and $diagnostic.EndsWith('Unproven array identity source or closed call')))
    }
    if (!$valid) { ++$failed }
    [pscustomobject]@{ Name=$name; Expected=$expected; Observed=$observed; Diagnostic=$diagnostic; Valid=$valid } |
        Export-Csv -LiteralPath "$work/summary.csv" -Append
}
$paths = @($lib,"$include/novaclr/api.h","$reference/Cases.dll","$native/Cases.dll","$native/consumer.exe",
    "$work/summary.csv") + @($framework | ForEach-Object { "$native/$_" })
if (!$Baseline) {
    $src = (Get-Item -LiteralPath "$PSScriptRoot/../../../src").FullName
    Copy-Item -LiteralPath "$PSScriptRoot/array_identity_test.cpp" -Destination $native
    Invoke-FrameworkProcess $native 'compile-private' $cl ($flags + @('/nologo','/W4','/WX','/utf-8','/EHsc',
        '/std:c++17','/D_ITERATOR_DEBUG_LEVEL=0','/I',$src,'/I',$include,'array_identity_test.cpp',
        '/Fe:private.exe','/link',$lib,'bcrypt.lib'))
    Invoke-FrameworkProcess $native 'private' "$native/private.exe" @()
    $paths += "$native/private.exe"
}
Get-FileHash -LiteralPath $paths | Export-Csv -LiteralPath "$work/hashes.csv"
Get-Content "$work/summary.csv"
if (!$Baseline -and $failed) { throw "$failed array identity cases failed" }
