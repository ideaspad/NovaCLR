#requires -Version 7.0
# Reuse the cases and Microsoft answers produced by array_identity.ps1.
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$Capture,
    [string]$SourceRoot = (Join-Path $PSScriptRoot '../../..'),
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [Parameter(Mandatory)][string]$OutDir
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/../framework/process.ps1"
if (Test-Path -LiteralPath $OutDir) { throw 'Choose a fresh output location' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$cl = (Get-Command cl.exe -CommandType Application).Source
$src = (Get-Item -LiteralPath "$SourceRoot/src").FullName
$lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
$inc = (Get-Item -LiteralPath "$Prefix/include").FullName
$catalog = "$src/bcl/net10/service_catalog.cpp"
$source = [IO.File]::ReadAllText($catalog)
$mode = if ($Configuration -eq 'Debug') { @('/MDd','/Od','/D_ITERATOR_DEBUG_LEVEL=0') } else { @('/MD','/O2') }
$framework = @('System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll')
foreach ($file in $framework + @('Cases.dll','upstream.c')) {
    Copy-Item -LiteralPath "$Capture/native/$file" -Destination $work
}
if ((Get-FileHash "$Capture/reference/Cases.dll").Hash -ne (Get-FileHash "$work/Cases.dll").Hash) {
    throw 'Reference and managed fixture differ'
}

# The catalog has two authenticated lookups, including the inline projection.
# Inject into both so a missing rule cannot be recovered by another lookup.
$anchor = 'for (const auto& rule : rules) {'
$operation = 'bool supports_service(Service operation) noexcept {'
if ($source.Split($anchor,[StringSplitOptions]::None).Count -ne 3 -or
    $source.Split($operation,[StringSplitOptions]::None).Count -ne 2) { throw 'Review injection anchors' }
$variants = [ordered]@{
    current=$source
    missing=$source.Replace($anchor,$anchor + ' if (rule.operation == Service::VolatileResult) continue;')
    disabled=$source.Replace($operation,$operation + ' if (operation == Service::ExactArrayIdentity) return false;')
}
$results = foreach ($name in $variants.Keys) {
    [IO.File]::WriteAllText("$work/$name.cpp",$variants[$name])
    Invoke-FrameworkProcess $work "$name-cpp" $cl ($mode + @('/nologo','/c','/W4','/WX','/std:c++17',
        '/utf-8','/EHsc',"/I$src","/I$src/bcl/net10","$name.cpp"))
    Invoke-FrameworkProcess $work "$name-link" $cl ($mode + @('/nologo','/W4','/WX','/TC','/std:c11',
        '/utf-8',"/I$inc",'upstream.c',"/Fe$name.exe",'/link',"/MAP:$name.map","$name.obj",$lib,'bcrypt.lib'))
    if (!(Select-String -LiteralPath "$work/$name.map" -SimpleMatch "$name.obj" -Quiet)) {
        throw "Missing object $name"
    }
    foreach ($method in 'Field','Generic','Null','Ordinary') {
        $id = "$name-$method"
        $request = @('Cases.dll','UserArrays.Cases',$method) + $framework
        $failed = $false
        try { Invoke-FrameworkProcess $work $id "$work/$name.exe" $request } catch { $failed = $true }

        $run = Get-Content "$work/commands.jsonl" -Tail 1 | ConvertFrom-Json
        $stdout = [IO.File]::ReadAllText("$work/$id.stdout").Trim()
        $stderr = [IO.File]::ReadAllText("$work/$id.stderr").Trim()
        if ($name -eq 'current' -or $method -eq 'Ordinary') {
            $expected = [IO.File]::ReadAllText("$Capture/reference/$method.stdout").Trim()
            $pass = !$failed -and $stdout -ceq $expected -and !$stderr
        } else {
            $reason = if ($name -eq 'missing') { 'Required CoreLib intrinsic is not bound' }
                      else { 'Service use is not authorized' }
            $pass = $failed -and !$run.TimedOut -and $run.ExitCode -eq 8 -and !$stdout -and
                    $stderr -cmatch '^status=8 stage=8 token=[a-f0-9]{8} il=[a-f0-9]{8} effects=0 steps=0 ' -and
                    $stderr.EndsWith($reason)
        }
        [pscustomobject]@{Case=$id;Passed=$pass;Result=$stdout;Detail=$stderr}
    }
}
$results | Export-Csv -LiteralPath "$work/results.csv"
Get-FileHash -LiteralPath @($catalog,$lib,$cl,$PSCommandPath,"$work/Cases.dll","$work/upstream.c") |
    Select-Object Hash,Path | Export-Csv -LiteralPath "$work/inputs.csv"
if (@($results | Where-Object Passed -eq $false).Count) { throw "Mismatch in $work/results.csv" }
