#requires -Version 7.0
# P04 on MSVC x64. Compile one fault-injection object from the same source
# revision as the installed runtime. The installed archive stays unchanged.
param(
    [Parameter(Mandatory)][string]$Prefix,
    [string]$SourceRoot = (Join-Path $PSScriptRoot '../../..'),
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [string]$Dotnet = 'dotnet',
    [Parameter(Mandatory)][string]$OutDir
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/../framework/process.ps1"
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$cl = (Get-Command cl.exe -CommandType Application).Source
$dn = (Get-Command $Dotnet -CommandType Application).Source
$sdk = Split-Path -Parent $dn
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$src = (Get-Item -LiteralPath "$SourceRoot/src").FullName
$lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
$header = (Get-Item -LiteralPath "$Prefix/include/novaclr/api.h").FullName
$include = Split-Path -Parent (Split-Path -Parent $header)
$mode = if ($Configuration -eq 'Debug') { @('/MDd','/Od') } else { @('/MD','/O2') }
$catalog = "$src/bcl/net10/service_catalog.cpp"
$before = Get-FileHash -LiteralPath $lib
Copy-Item -LiteralPath "$PSScriptRoot/Capability.cs", "$PSScriptRoot/CapabilityReference.cs",
    "$PSScriptRoot/../novel/novel.c" -Destination $work
$common = @($csc, '-nologo', '-noconfig', '-nostdlib+', '-langversion:14', '-optimize+',
    '-deterministic+', '-warnaserror+', "-r:$ref/System.Runtime.dll")
Invoke-FrameworkProcess $work 'fixture' $dn ($common + @('-target:library','-out:Novel.dll','Capability.cs'))
Invoke-FrameworkProcess $work 'oracle' $dn ($common + @('-target:exe','-out:Oracle.dll','-r:Novel.dll',
    "-r:$ref/System.Console.dll",'CapabilityReference.cs'))
'{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}' |
    Set-Content -LiteralPath "$work/Oracle.runtimeconfig.json" -Encoding utf8NoBOM
Invoke-FrameworkProcess $work 'microsoft' $dn @('./Oracle.dll')
$rows = @(Import-Csv -LiteralPath "$work/microsoft.stdout")
if (($rows.result -join ',') -cne '14,14,-6,-6') { throw 'Unexpected reference output' }
foreach ($file in 'System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll') {
    Copy-Item -LiteralPath "$fx/$file" -Destination $work
}

# Change only the local matching loop. The missing entry must still be
# recognized as a required intrinsic even when no matching rule is available.
$source = [IO.File]::ReadAllText($catalog)
# The catalog has two authenticated lookups, including the inline projection.
# Inject into both so a missing rule cannot be recovered by another lookup.
$anchor = 'for (const auto& rule : rules) {'
if ($source.Split($anchor, [StringSplitOptions]::None).Count -ne 3) {
    throw 'Review the service lookup site before running the injection'
}
$bad = $source.Replace($anchor, $anchor + ' if (rule.operation == Service::ContainsReferences) continue;')
[IO.File]::WriteAllText("$work/omitted.cpp", $bad)
$compile = @('/nologo','/c','/EHsc','/std:c++17','/utf-8','/W4','/WX') + $mode +
    @("/I$src","/I$src/bcl/net10","/I$include",'/sourceDependencies','private.json','omitted.cpp')
if ($Configuration -eq 'Debug') { $compile += '/D_ITERATOR_DEBUG_LEVEL=0' }
Invoke-FrameworkProcess $work 'private' $cl $compile
$results = foreach ($variant in 'installed','omitted') {
    $link = @('/nologo','/TC','/std:c11','/utf-8','/W4','/WX') + $mode +
        @("/I$include",'/sourceDependencies',"$variant.json",'novel.c',"/Fe$variant.exe",'/link',"/MAP:$variant.map")
    if ($variant -eq 'omitted') { $link += 'omitted.obj' }
    Invoke-FrameworkProcess $work "$variant-link" $cl ($link + @($lib,'bcrypt.lib'))
    if ((Get-Content -LiteralPath "$work/$variant.json" -Raw | ConvertFrom-Json).Data.Includes -notcontains $header) {
        throw 'Expected the installed public header'
    }
    if ($variant -eq 'omitted' -and
        !(Select-String -LiteralPath "$work/$variant.map" -SimpleMatch 'omitted.obj' -Quiet)) {
        throw 'Linker did not use the test object'
    }
    foreach ($method in 'NumberFill','NestedFill') {
        $test = "$variant-$method"
        $expected = @($rows | Where-Object method -eq $method)
        $failed = $false
        try {
            Invoke-FrameworkProcess $work $test "$work/$variant.exe" (@($method) + $expected.input)
        } catch {
            $failed = $true
        }
        $actual = @(Get-Content -LiteralPath "$work/$test.stdout")
        $reason = @(Get-Content -LiteralPath "$work/$test.stderr")
        if ($variant -eq 'installed') {
            $want = @('method,input,result') + @($expected | ForEach-Object { "$($_.method),$($_.input),$($_.result)" })
            $pass = !$failed -and $expected.Count -eq 2 -and ($actual -join '|') -ceq ($want -join '|')
        } else {
            $run = Get-Content -LiteralPath "$work/commands.jsonl" -Tail 1 | ConvertFrom-Json
            $pass = $failed -and !$run.TimedOut -and $run.ExitCode -eq 1 -and
                $actual.Count -eq 1 -and $actual[0] -ceq 'method,input,result' -and
                $reason -ccontains 'Required CoreLib intrinsic is not bound' -and
                @($reason -match '^status=8 stage=8 effects=0 token=[a-f0-9]{8} il=[a-f0-9]{8} file=[a-f0-9]{8} steps=0$').Count -eq 1
        }
        [pscustomobject]@{ Test = $test; Passed = $pass; Detail = $reason[-1] }
    }
}
$results | Export-Csv -LiteralPath "$work/results.csv"
$files = @(Get-ChildItem -LiteralPath $work -File | Where-Object Extension -in '.cs','.dll','.c','.cpp','.exe','.obj')
Get-FileHash -LiteralPath ($files.FullName + @($PSCommandPath,$lib,$header,$catalog,$csc,$cl)) |
    Select-Object Hash,Path | Export-Csv -LiteralPath "$work/inputs.csv"
if ((Get-FileHash -LiteralPath $lib).Hash -ne $before.Hash) { throw 'Archive changed during test' }
if (@($results | Where-Object Passed -eq $false).Count) { throw "P04 mismatch, see $work/results.csv" }
Write-Host "Fill and missing intrinsic checks passed in $Configuration"
