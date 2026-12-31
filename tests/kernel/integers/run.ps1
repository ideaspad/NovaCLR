#requires -Version 7.0
# From an MSVC developer shell. Snapshot contains src, include and novaclr.lib.
# ./run.ps1 -Snapshot $build -Dotnet $dn -Configuration Release -OutDir $newPath
param(
    [string]$Snapshot,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [string]$Compiler = 'cl.exe',
    [string]$ProcessScript = "$PSScriptRoot/../framework/process.ps1",
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [switch]$ReferenceOnly
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. $ProcessScript
if (!$ReferenceOnly -and !$Snapshot) { throw 'Specify a snapshot or choose -ReferenceOnly' }
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$fx = Join-Path $sdk 'shared/Microsoft.NETCore.App/10.0.14'

$managed = (New-Item -ItemType Directory -Path "$work/reference").FullName
Write-Host "Integer $Configuration evidence: $work"
Copy-Item -LiteralPath "$PSScriptRoot/Reference.cs","$PSScriptRoot/Integers.cs","$PSScriptRoot/EdgeEmit.cs" -Destination $managed
$options = @($csc,'-nologo','-noconfig','-nostdlib+','-langversion:14','-deterministic+','-warnaserror+',
    "-r:$ref/System.Runtime.dll")
Invoke-FrameworkProcess $managed 'compile-reference' $dn ($options + @('-target:exe','-optimize+','-out:Reference.dll',
    "-r:$ref/System.Console.dll","-r:$ref/System.Runtime.InteropServices.dll",'Reference.cs'))
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$managed/Reference.runtimeconfig.json" -Value $config -Encoding utf8NoBOM

Invoke-FrameworkProcess $managed 'compile-emit' $dn ($options + @('-target:exe','-optimize+','-out:EdgeEmit.dll',
    "-r:$ref/System.Collections.Immutable.dll","-r:$ref/System.Reflection.Metadata.dll",'EdgeEmit.cs'))
Set-Content -LiteralPath "$managed/EdgeEmit.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
Invoke-FrameworkProcess $managed 'emit' $dn @('EdgeEmit.dll')
$images = [ordered]@{ edges = @('Edges.dll','Independent.Edges',4) }
foreach ($variant in 'optimized','unoptimized') {
    $opt = if ($variant -eq 'optimized') { '-optimize+' } else { '-optimize-' }
    New-Item -ItemType Directory -Path "$managed/$variant" | Out-Null
    Invoke-FrameworkProcess $managed "compile-$variant" $dn ($options + @('-target:library',$opt,
        "-out:$variant/Integers.dll",'Integers.cs'))
    $images[$variant] = @("$variant/Integers.dll",'Independent.Integers',76)
}
foreach ($name in $images.Keys) {
    $argsForRunner = @('Reference.dll',$images[$name][0],$images[$name][1],"$name-events.csv")
    Invoke-FrameworkProcess $managed $name $dn $argsForRunner
    $rows = [IO.File]::ReadAllLines("$managed/$name.stdout")
    $events = @(Import-Csv -LiteralPath "$managed/$name-events.csv")
    if ($rows.Count -ne (46 * $images[$name][2]) -or $rows.Count -ne $events.Count) {
        throw "Missing reference rows for $name"
    }
    $checks = if ($name -eq 'edges') {
        'FiniteNan,0,-900002','FiniteSingle,0,-900002','FiniteDouble,0,-900002','UnsignedWiden,-1,1073741823'
    } else {
        'SignedQuotient,-1,-900002','SignedRemainder,-1,-900002','LongRemainder,-1,-900002',
        'UnsignedRemainder,0,-900001','CallOrder,2147483647,41','CallOrder,0,52','Bounds,-1,1243',
        'ArrayI1,128,-128','IndirectU2,-1,262140','DoubleToU1,-3,0','DoubleToI1,0,-900002',
        'ArrayI8,-2147483648,-2147483648','ArrayI,2147483647,2147483647','IndirectI,-42,-168','IndirectI8,42,168'
    }
    foreach ($check in $checks) {
        $at = [Array]::IndexOf($rows,$check)
        if ($at -lt 0) { throw "Missing independent invariant $check" }
        if ($check.EndsWith(',-900002') -and $events[$at].type -cne 'System.OverflowException') {
            throw "Unexpected exception type for $check"
        }
    }
}
foreach ($suffix in '.stdout','-events.csv') {
    if ((Get-FileHash "$managed/optimized$suffix").Hash -ne (Get-FileHash "$managed/unoptimized$suffix").Hash) {
        throw "Optimization-dependent Microsoft results in $suffix"
    }
}
if ($ReferenceOnly) { return }

$cl = (Get-Command $Compiler -CommandType Application | Select-Object -First 1).Source
$lib = (Get-Item -LiteralPath "$Snapshot/novaclr.lib").FullName
$header = (Get-Item -LiteralPath "$Snapshot/include/novaclr/api.h").FullName
$include = Split-Path -Parent (Split-Path -Parent $header)
$src = (Get-Item -LiteralPath "$Snapshot/src").FullName

$native = "$PSScriptRoot/../numeric"
Copy-Item -LiteralPath "$native/consumer.c","$native/trace.cpp" -Destination $work
$settings = if ($Configuration -eq 'Release') { @('/MD','/O2','/DNDEBUG') } else { @('/MDd','/Od','/RTC1') }
$common = @('/nologo','/W4','/WX','/utf-8','/I',$include) + $settings
Invoke-FrameworkProcess $work 'compile-consumer' $cl ($common + @('/TC','/std:c11','/sourceDependencies',
    'consumer-deps.json','consumer.c','/Fe:consumer.exe','/link',$lib,'bcrypt.lib'))
$headers = (Get-Content -LiteralPath "$work/consumer-deps.json" -Raw | ConvertFrom-Json).Data.Includes
if ($headers -notcontains $header) { throw 'Wrong public header' }
$cpp = $common
if ($Configuration -eq 'Debug') { $cpp += '/D_ITERATOR_DEBUG_LEVEL=0' }
Invoke-FrameworkProcess $work 'compile-trace' $cl ($cpp + @('/TP','/std:c++17','/EHsc','/I',$src,
    'trace.cpp','/Fe:trace.exe','/link',$lib,'bcrypt.lib'))
$commonFiles = @($header,$lib,$PSCommandPath,$csc,$cl,"$work/consumer.exe","$work/trace.exe",
    "$managed/Reference.dll","$managed/Reference.cs","$managed/Integers.cs","$managed/EdgeEmit.cs","$work/consumer.c","$work/trace.cpp")
$framework = @('System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll')
Get-FileHash -LiteralPath ($commonFiles + @($framework | ForEach-Object { "$fx/$_" })) |
    Select-Object Hash, @{Name='File';Expression={[IO.Path]::GetFileName($_.Path)}} |
    Export-Csv -LiteralPath "$work/hashes.csv"

$bad = 0
foreach ($name in $images.Keys) {
    $folder = (New-Item -ItemType Directory -Path "$work/$name").FullName
    $file = $images[$name][0]
    $type = $images[$name][1]
    $dll = [IO.Path]::GetFileName($file)
    Copy-Item -LiteralPath "$managed/$file" -Destination $folder
    foreach ($component in $framework) { Copy-Item -LiteralPath "$fx/$component" -Destination $folder }
    $digest = (Get-FileHash -LiteralPath "$folder/$dll").Hash
    if ($digest -ne (Get-FileHash -LiteralPath "$managed/$file").Hash) { throw "Input mismatch $name" }
    $expected = [IO.File]::ReadAllLines("$managed/$name.stdout")
    # Only requests reach the native processes. Neither receives expected values.
    $requests = foreach ($row in $expected) {
        if ($row -cnotmatch '^([A-Za-z0-9_]+),(-|-?[0-9]+),-?[0-9]+$') { throw "Unexpected row $row" }
        "$($Matches[1]) $($Matches[2])"
    }
    Set-Content -LiteralPath "$folder/requests.txt" -Value $requests -Encoding ascii
    foreach ($route in 'consumer','trace') {
        $exited = $true
        try {
            Invoke-FrameworkProcess $folder $route "$work/$route.exe" @($dll,$type)
        } catch {
            $exited = $false
            Write-Warning $_.Exception.Message
        }
        $observed = [IO.File]::ReadAllLines("$folder/$route.stdout")
        $diff = @(for ($i = 0; $i -lt [Math]::Max($observed.Length,$expected.Length); $i++) {
            $want = if ($i -lt $expected.Length) { $expected[$i] } else { '<absent>' }
            $saw = if ($i -lt $observed.Length) { $observed[$i] } else { '<absent>' }
            if ($want -cne $saw) { [pscustomobject]@{ Request=$i+1; Expected=$want; Actual=$saw } }
        })
        if ($diff.Count) { $diff | Export-Csv -LiteralPath "$folder/$route-diff.csv" }
        if (!$exited -or $diff.Count) { ++$bad }
        $record = [pscustomobject]@{ Input=$name; SHA256=$digest; Client=$route; ExitedOK=$exited;
            Expected=$expected.Count; Observed=$observed.Count; Differences=$diff.Count }
        $record | Export-Csv -LiteralPath "$work/summary.csv" -Append
        Write-Host "$name $route exited=$exited rows=$($observed.Count) differences=$($diff.Count)"
    }

    $seen = @(Import-Csv -LiteralPath "$folder/coverage.csv" | Where-Object { [long]$_.executed -gt 0 } |
        ForEach-Object { $_.cil_hex })
    $required = if ($name -eq 'edges') {
        '89','c3'
    } else {
        '5b','5c','5d','5e','d6','d7','d8','d9','da','db','82','83','84','85','86','87','88','8a','8b',
        'b3','b4','b5','b6','b7','b8','b9','ba','d4','d5','46','47','48','49','4a','4b','4c','4d',
        '52','53','54','55','df','90','91','92','93','94','95','96','97','9b','9c','9d','9e','9f'
    }
    $missing = @($required | Where-Object { $seen -cnotcontains $_ })
    if ($missing.Count) {
        ++$bad
        Write-Warning "Missing CIL execution $name ($($missing -join ', '))"
    }
    # No filters, rethrows or finally blocks in these inputs. Each caught
    # first-chance exception must correspond to exactly one handler entry.
    $reference = @(Import-Csv -LiteralPath "$managed/$name-events.csv")
    $actual = @(Import-Csv -LiteralPath "$folder/events.csv")
    $failures = 0
    for ($index = 0; $index -lt $actual.Count; ++$index) {
        $row = $actual[$index]
        $event = $reference[$index]
        if ([int]$row.request -ne ($index + 1) -or $event.request -ne $row.request -or
            $event.handlers -ne $row.handlers -or [int]$row.cleanups -ne 0 -or [int]$row.steps -le 0) {
            ++$failures
        }
    }
    if ($failures -or $actual.Count -ne $reference.Count) {
        ++$bad
        Write-Warning "$name handler discrepancies $failures. Events $($actual.Count)/$($reference.Count)"
    }
}
if ($bad) { throw "$bad failed combinations. See $work/summary.csv and corresponding stderr and diff files." }
