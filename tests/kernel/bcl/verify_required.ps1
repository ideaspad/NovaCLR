#requires -Version 7.0
# B5/P04. Only the private matching object is replaced. The installed archive,
# framework bytes and C11 consumer remain identical to the successful controls.
param(
    [Parameter(Mandatory)][string]$Prefix,
    [string]$SourceRoot = (Join-Path $PSScriptRoot '../../..'),
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$Dotnet = 'dotnet',
    [Parameter(Mandatory)][string]$OutDir
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/../framework/process.ps1"
if (Test-Path -LiteralPath $OutDir) { throw 'Choose an empty evidence location' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$dn = (Get-Command $Dotnet -CommandType Application).Source
$cl = (Get-Command cl.exe -CommandType Application).Source
$sdk = Split-Path -Parent $dn
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$src = (Get-Item -LiteralPath "$SourceRoot/src").FullName
$lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
$header = (Get-Item -LiteralPath "$Prefix/include/novaclr/api.h").FullName
$include = Split-Path -Parent (Split-Path -Parent $header)
$priv = "$src/bcl/net10"
$catalog = "$priv/service_catalog.cpp"
$before = (Get-FileHash -LiteralPath $lib).Hash
$mode = if ($Configuration -eq 'Debug') { @('/MDd','/Od','/D_ITERATOR_DEBUG_LEVEL=0') } else { @('/MD','/O2') }
& "$PSScriptRoot/../vm/transfer/run.ps1" -ReferenceOnly -OutDir "$work/transfer" -Dotnet $dn
$inputDir = "$work/transfer"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$baseOptions = @($csc,'-nologo','-noconfig','-nostdlib+','-langversion:14','-optimize+',
    '-deterministic+','-warnaserror+','-r:System.Private.CoreLib.dll')
Invoke-FrameworkProcess $inputDir 'atomic-library' $dn ($baseOptions + @('-target:library',
    '-out:RequiredAtomics.dll',"$PSScriptRoot/RequiredAtomics.cs"))
Copy-Item -LiteralPath "$inputDir/Reference.runtimeconfig.json" -Destination "$inputDir/Atomic.runtimeconfig.json"
Invoke-FrameworkProcess $inputDir 'atomic-oracle' $dn ($baseOptions + @('-target:exe',
    '-out:Atomic.dll','-r:RequiredAtomics.dll','-r:System.Runtime.dll',"-r:$fx/System.Console.dll",
    "$PSScriptRoot/RequiredAtomicsReference.cs"))
Invoke-FrameworkProcess $inputDir 'oracle-run' $dn @('./Atomic.dll')
$reference = @(Import-Csv -LiteralPath "$inputDir/microsoft.stdout") +
             @(Import-Csv -LiteralPath "$inputDir/oracle-run.stdout")
$source = [IO.File]::ReadAllText($catalog)
# The catalog has two authenticated lookups, including the inline projection.
# Inject into both so a missing rule cannot be recovered by another lookup.
$anchor = 'for (const auto& rule : rules) {'
if ($source.Split($anchor, [StringSplitOptions]::None).Count -ne 3) { throw 'Review lookup before injection' }
$matrix = [ordered]@{
    MoveBytes='CopyData'
    MoveReferences='CopyReference'
    PollGc='CopyReference'
    AtomicExchange='Swap'
    AtomicCompareExchange='SwapIf'
    AtomicExchangeAdd='Add'
    AtomicBarrier='Fence'
}
$results = foreach ($operation in $matrix.Keys) {
    $method = $matrix[$operation]
    $expected = @($reference | Where-Object method -eq $method)
    if ($expected.Count -ne 2) { throw "No reference for $method" }
    $type = if ($method.StartsWith('Copy')) { 'Transfer' } else { 'RequiredAtomics' }
    $body = $source.Replace($anchor, $anchor + " if (rule.operation == Service::$operation) continue;")
    [IO.File]::WriteAllText("$inputDir/$operation.cpp",$body)
    $opts = @('/nologo','/c','/W4','/WX','/utf-8','/std:c++17','/EHsc',"/I$src","/I$priv",
        "/I$include","$operation.cpp")
    Invoke-FrameworkProcess $inputDir "$operation-compile" $cl ($opts + $mode)
    foreach ($variant in 'installed','omitted') {
        $case = "$operation-$variant"
        $link = @('/nologo','/W4','/WX','/TC','/std:c11','/utf-8',"/I$include",
            ('/DNOVA_FIXTURE_DLL="' + $type + '.dll"'),('/DNOVA_FIXTURE_TYPE="Unrelated.' + $type + '"'),
            "$PSScriptRoot/../novel/novel.c","/Fe$case.exe") + $mode + @('/link',"/MAP:$case.map")
        if ($variant -eq 'omitted') { $link += "$operation.obj" }
        Invoke-FrameworkProcess $inputDir "$case-link" $cl ($link + @($lib,'bcrypt.lib'))
        if ($variant -eq 'omitted' -and
            !(Select-String -LiteralPath "$inputDir/$case.map" -SimpleMatch "$operation.obj" -Quiet)) {
            throw "Missing test object $operation"
        }
        $failed = $false
        try {
            Invoke-FrameworkProcess $inputDir $case "$inputDir/$case.exe" (@($method) + $expected.input)
        } catch { $failed = $true }
        $run = Get-Content -LiteralPath "$inputDir/commands.jsonl" -Tail 1 | ConvertFrom-Json
        $actual = @(Get-Content -LiteralPath "$inputDir/$case.stdout")
        $err = @(Get-Content -LiteralPath "$inputDir/$case.stderr")
        $expectedLines = @('method,input,result') +
            @($expected | ForEach-Object { "$($_.method),$($_.input),$($_.result)" })
        if ($variant -eq 'installed') {
            $pass = !$failed -and (($actual -join '|') -ceq ($expectedLines -join '|'))
        } else {
            $failure = if ($operation -in 'MoveBytes','MoveReferences') {
                'No verified service or managed body'
            } else { 'Required CoreLib intrinsic is not bound' }
            $pass = $failed -and !$run.TimedOut -and $run.ExitCode -eq 1 -and
                $actual.Count -eq 1 -and $actual[0] -ceq 'method,input,result' -and
                $err -ccontains $failure -and
                @($err -match '^status=8 stage=8 effects=0 token=[a-f0-9]{8} il=[a-f0-9]{8} file=[a-f0-9]{8} steps=0$').Count -eq 1
        }
        [pscustomobject]@{Case=$case;Passed=$pass;Detail=$err[-1]}
    }
}
$results | Export-Csv -LiteralPath "$work/results.csv"
$inputs = @($PSCommandPath,$catalog,$header,$lib,$dn,$cl,$csc,"$PSScriptRoot/RequiredAtomics.cs",
    "$PSScriptRoot/RequiredAtomicsReference.cs","$PSScriptRoot/../novel/novel.c") +
    @(Get-ChildItem -LiteralPath $inputDir -File | Where-Object Extension -in '.cpp','.dll','.obj','.exe' |
      Select-Object -ExpandProperty FullName)
Get-FileHash -LiteralPath $inputs | Select-Object Hash,Path | Export-Csv -LiteralPath "$work/inputs.csv"
if ((Get-FileHash -LiteralPath $lib).Hash -ne $before) { throw 'Installed library changed' }
if (@($results | Where-Object Passed -eq $false).Count) { throw "Mismatch in $work/results.csv" }
Write-Host "B5 and required atomic service checks passed in $Configuration"
