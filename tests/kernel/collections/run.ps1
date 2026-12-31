#requires -Version 7.0
# Internal x64 trace test. SourceRoot and the library must be the same build.
# Supply -Cases with the original KernelCases.dll to include Dispatch(7/-3).
# The independent collection fixture always builds and runs its Microsoft
# oracle. -ReferenceOnly stops there. -Case selects the NovaCLR workloads.
param(
    [string]$Prefix,
    [string]$SourceRoot = (Join-Path $PSScriptRoot '../../..'),
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [string]$Cases,
    [ValidateSet('All','Interfaces','List')][string]$Case = 'All',
    [switch]$ReferenceOnly
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/../framework/process.ps1"
if (!$ReferenceOnly -and !$Prefix) { throw 'Supply -Prefix or use -ReferenceOnly' }
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
Write-Host "Collection inputs and evidence: $work"
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$fx = Join-Path $sdk 'shared/Microsoft.NETCore.App/10.0.14'
foreach ($file in 'CollectionCases.cs', 'Reference.cs') {
    Copy-Item -LiteralPath "$PSScriptRoot/$file" -Destination $work
}
$options = @($csc, '-nologo', '-noconfig', '-nostdlib+', '-langversion:14', '-optimize+',
    '-deterministic+', '-warnaserror+', "-r:$ref/System.Runtime.dll", "-r:$ref/System.Collections.dll")
Invoke-FrameworkProcess $work 'cases' $dn ($options + @('-target:library','-out:CollectionCases.dll','CollectionCases.cs'))
if ($Cases) {
    Copy-Item -LiteralPath $Cases -Destination "$work/KernelCases.dll"
    $digest = (Get-FileHash -LiteralPath "$work/KernelCases.dll").Hash
    if ($digest -ne '8D3B4D87A0B0453BF96A4BE896D2E06485EB28954AEE5F1538C9AAEBD1C148D3') {
        throw 'Expected original KernelCases.dll from tests/kernel/reference/verify.ps1'
    }
    $options += @('-define:KERNEL_CASES', '-r:KernelCases.dll')
}
Invoke-FrameworkProcess $work 'reference' $dn ($options + @('-target:exe','-out:Reference.dll',
    '-r:CollectionCases.dll',"-r:$ref/System.Console.dll",'Reference.cs'))
'{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}' |
    Set-Content -LiteralPath "$work/Reference.runtimeconfig.json" -Encoding utf8NoBOM
Invoke-FrameworkProcess $work 'microsoft' $dn @('Reference.dll')
$rows = @(Import-Csv -LiteralPath "$work/microsoft.stdout")
$expectedRows = if ($Cases) { 8 } else { 6 }
if ($rows.Count -ne $expectedRows) { throw 'Incomplete Microsoft reference' }
foreach ($file in 'System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll') {
    Copy-Item -LiteralPath "$fx/$file" -Destination $work
}
$files = @(Get-ChildItem -LiteralPath $work -File | Where-Object Extension -in '.dll','.cs','.json')
Get-FileHash -LiteralPath ($files.FullName + @($PSCommandPath,$csc,"$PSScriptRoot/../framework/process.ps1")) |
    Select-Object Path, Hash | Export-Csv -LiteralPath "$work/inputs.csv"
if ($ReferenceOnly) { return }

$cl = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
$include = (Get-Item -LiteralPath "$SourceRoot/src").FullName
$lib = if (Test-Path -LiteralPath "$Prefix/lib/novaclr.lib") {
    (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
} else {
    (Get-Item -LiteralPath "$Prefix/novaclr.lib").FullName
}
Copy-Item -LiteralPath "$PSScriptRoot/collection_trace.cpp" -Destination $work
$mode = if ($Configuration -eq 'Debug') { @('/MDd','/D_ITERATOR_DEBUG_LEVEL=0','/Od','/RTC1') } else { @('/MD','/O2','/DNDEBUG') }
Invoke-FrameworkProcess $work 'compile' $cl (@('/nologo','/std:c++17','/W4','/WX','/EHsc','/utf-8') +
    $mode + @('/I',$include,'/sourceDependencies','includes.json','collection_trace.cpp',
               '/Fe:trace.exe','/link',$lib,'bcrypt.lib'))
Get-FileHash -LiteralPath @($cl, $lib, "$work/collection_trace.cpp","$work/trace.exe","$work/includes.json") |
    Select-Object Path, Hash | Export-Csv -LiteralPath "$work/native.csv"
$failed = @()
$summary = @()
foreach ($row in $rows) {
    $group = if ($row.Method -in 'Alternate','CursorFault') { 'Interfaces' } else { 'List' }
    if ($Case -ne 'All' -and $group -ne $Case) { continue }
    $name = "$($row.Method)-$($row.Input)"
    $failure = ''
    try {
        Invoke-FrameworkProcess $work $name "$work/trace.exe" @($row.Method, $row.Input)
        $observed = @(Import-Csv -LiteralPath "$work/$name.stdout")
        if ($observed.Count -ne 3 -or ($observed.Mode -join ',') -ne 'fresh,reuse,rebuild') {
            throw 'Missing invocation mode'
        }
        foreach ($sample in $observed) {
            if ($sample.Result -ne $row.Result) { throw "Result disagrees with Microsoft for $name" }
        }
    } catch {
        $failure = $_.Exception.Message
        if (Test-Path -LiteralPath "$work/$name.stderr") {
            $detail = Get-Content -LiteralPath "$work/$name.stderr" -Tail 1
            if ($detail -and !$detail.StartsWith('caller=')) { $failure += " $detail" }
        }
        $failed += "$name $failure"
    }
    $summary += [pscustomobject]@{
        Method = $row.Method
        Input = $row.Input
        Microsoft = $row.Result
        Passed = !$failure
        Error = $failure
    }
}
$summary | Export-Csv -LiteralPath "$work/results.csv"
if ($failed.Count) { throw ($failed -join [Environment]::NewLine) }
Write-Host "Collection traces OK ($Case)"
