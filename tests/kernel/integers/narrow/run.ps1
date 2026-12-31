#requires -Version 7.0
# MSVC x64 developer shell. The snapshot contains include/ and novaclr.lib.
# ./run.ps1 -Snapshot $build -Dotnet $dn -OutDir $newDirectory -Configuration Release
param(
    [Parameter(Mandatory)][string]$Snapshot,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [string]$Compiler = 'cl.exe',
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/../../framework/process.ps1"
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$out = (New-Item -ItemType Directory -Path $OutDir).FullName
$refWork = (New-Item -ItemType Directory -Path "$out/reference").FullName
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$cl = (Get-Command $Compiler -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$lib = (Get-Item -LiteralPath "$Snapshot/novaclr.lib").FullName
$include = (Get-Item -LiteralPath "$Snapshot/include").FullName
Copy-Item -LiteralPath "$PSScriptRoot/NarrowEmit.cs" -Destination $refWork
$refs = @('Runtime','Console','Runtime.InteropServices','Reflection.Metadata','Collections','Collections.Immutable')
$argsCsc = @($csc,'-nologo','-noconfig','-nostdlib+','-langversion:14','-deterministic+',
    '-warnaserror+','-optimize+','-target:exe','-out:NarrowEmit.dll','NarrowEmit.cs')
Invoke-FrameworkProcess $refWork 'compile' $dn ($argsCsc + @($refs | ForEach-Object { "-r:$ref/System.$_.dll" }))
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$refWork/NarrowEmit.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
Invoke-FrameworkProcess $refWork 'expected' $dn @('NarrowEmit.dll')
$rows = [IO.File]::ReadAllLines("$refWork/expected.stdout")
if ($rows.Count -ne (6 * 4 * 29) -or $rows -cnotcontains 'Indirect04,128,-128' -or
    $rows -cnotcontains 'Arg05,-1,255' -or $rows -cnotcontains 'Return06,32768,-32768' -or
    $rows -cnotcontains 'Local07,-1,65535') { throw 'Unexpected narrow reference results' }

Copy-Item -LiteralPath "$PSScriptRoot/../../numeric/consumer.c" -Destination $out
$flags = if ($Configuration -eq 'Release') { @('/MD','/O2','/DNDEBUG') } else { @('/MDd','/Od','/RTC1') }
Invoke-FrameworkProcess $out 'compile' $cl ($flags + @('/nologo','/W4','/WX','/utf-8','/TC','/std:c11',
    '/I',$include,'consumer.c','/Fe:consumer.exe','/link',$lib,'bcrypt.lib'))
foreach ($name in 'System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll') {
    Copy-Item -LiteralPath "$fx/$name" -Destination $out
}
Copy-Item -LiteralPath "$refWork/Narrow.dll" -Destination $out
$requests = $rows -replace ',[^,]+$','' -replace ',', ' '
Set-Content -LiteralPath "$out/requests.txt" -Value $requests -Encoding ascii
$inputs = @('Narrow.dll','Independent.Narrow')
Invoke-FrameworkProcess $out 'actual' "$out/consumer.exe" $inputs
$actual = [IO.File]::ReadAllLines("$out/actual.stdout")
if ($actual.Count -ne $rows.Count) { throw 'Incomplete narrow execution' }
for ($i = 0; $i -lt $rows.Count; ++$i) {
    if ($rows[$i] -cne $actual[$i]) { throw "Expected $($rows[$i]), got $($actual[$i])" }
}

# The public i32 table must not resolve either narrow helper directly. An
# independent valid request on the same context must still work afterwards.
$bad = @(foreach ($t in 2..7) { "Narrow0$t"; "ReadArg0$t" })
$retry = @($bad | ForEach-Object { "$_ 0" }) + @('Return06 32768')
Set-Content -LiteralPath "$out/requests.txt" -Value $retry -Encoding ascii
$rejected = $false
try {
    Invoke-FrameworkProcess $out 'negative' "$out/consumer.exe" $inputs
} catch {
    $last = Get-Content -LiteralPath "$out/commands.jsonl" -Tail 1 | ConvertFrom-Json
    if ($last.Name -ne 'negative' -or $last.ExitCode -ne 1 -or $last.TimedOut) { throw }
    $rejected = $true
}
$negative = [IO.File]::ReadAllLines("$out/negative.stdout")
$errors = [IO.File]::ReadAllLines("$out/negative.stderr")
if (!$rejected -or $negative.Count -ne 13 -or $errors.Count -ne 12 -or
    $negative[-1] -cne 'Return06,32768,-32768') { throw 'Narrow rejection or recovery failed' }
for ($i = 0; $i -lt $bad.Count; ++$i) {
    if ($negative[$i] -cne "$($bad[$i]),0,rejected" -or
        !$errors[$i].StartsWith("$($bad[$i])(0) status=6 stage=6 effects=0 steps=0 ")) {
        throw "Expected a resolution failure before execution for $($bad[$i])"
    }
}
Write-Host "$Configuration narrow ABI OK: 696 results, 12 signature rejections and 1 recovery"
