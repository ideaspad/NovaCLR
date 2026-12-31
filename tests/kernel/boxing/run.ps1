#requires -Version 7.0
# Snapshot contains src, include and novaclr.lib from one build.
# ./run.ps1 -Snapshot $build -Dotnet $dn -Configuration Release -OutDir $newPath
param(
    [Parameter(Mandatory)][string]$Snapshot,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [string]$Compiler = 'cl.exe',
    [string]$ProcessScript = "$PSScriptRoot/../framework/process.ps1",
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. $ProcessScript
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$cl = (Get-Command $Compiler -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$fx = Join-Path $sdk 'shared/Microsoft.NETCore.App/10.0.14'
$lib = (Get-Item -LiteralPath "$Snapshot/novaclr.lib").FullName
$header = (Get-Item -LiteralPath "$Snapshot/include/novaclr/api.h").FullName
$include = Split-Path -Parent (Split-Path -Parent $header)
$src = (Get-Item -LiteralPath "$Snapshot/src").FullName

$managed = "$work/reference"
$images = & "$PSScriptRoot/reference.ps1" -OutDir $managed -Dotnet $dn -ProcessScript $ProcessScript
Copy-Item -LiteralPath "$PSScriptRoot/../numeric/consumer.c","$PSScriptRoot/../numeric/trace.cpp",
    "$PSScriptRoot/lifetime.cpp" -Destination $work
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

Invoke-FrameworkProcess $work 'compile-lifetime' $cl ($cpp + @('/TP','/std:c++17','/EHsc','/I',$src,
    'lifetime.cpp','/Fe:lifetime.exe','/link',$lib,'bcrypt.lib'))
$commonFiles = @($header,$lib,$PSCommandPath,$csc,$cl,"$work/consumer.exe","$work/trace.exe","$work/lifetime.exe",
    "$managed/Reference.dll","$managed/Reference.cs","$managed/BoxEmit.cs","$managed/Places.cs",
    "$work/consumer.c","$work/trace.cpp","$work/lifetime.cpp","$PSScriptRoot/reference.ps1")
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

    if ($name.StartsWith('limits-')) {
        $requests = foreach ($row in $expected) {
            if ($row -cmatch '^([A-Za-z]+),41,') { "$($Matches[1]) 41" }
        }
        if ($requests.Count -ne 3) { throw "Missing limit requests" }
        $status = 8
    } elseif ($name -eq 'boxes') {
        $requests = @('Invalid 41')
        $status = 5
    }
    if ($name.StartsWith('limits-') -or $name -eq 'boxes') {
        Set-Content -LiteralPath "$folder/requests.txt" -Value $requests -Encoding ascii
        Copy-Item -LiteralPath "$folder/requests.txt" -Destination "$folder/negative.txt"
        try {
            Invoke-FrameworkProcess $folder 'negative' "$work/consumer.exe" @($dll,$type)
            ++$bad
            Write-Warning "Unexpected admission of unsupported or invalid code $name"
        } catch {
            $last = Get-Content "$folder/commands.jsonl" -Tail 1 | ConvertFrom-Json
            if ($last.ExitCode -ne 1 -or $last.TimedOut) { throw }
        }
        $diagnostics = [IO.File]::ReadAllLines("$folder/negative.stderr")
        $responses = [IO.File]::ReadAllLines("$folder/negative.stdout")
        if ($diagnostics.Count -ne $requests.Count -or $responses.Count -ne $requests.Count) {
            ++$bad
            Write-Warning "Missing negative results $name"
        } else {
            for ($n = 0; $n -lt $requests.Count; ++$n) {
                $method = $requests[$n].Split(' ')[0]
                if ($diagnostics[$n] -cnotmatch "^$method\(41\) status=$status stage=8 effects=0 steps=0 " -or
                    $responses[$n] -cne "$method,41,rejected") {
                    ++$bad
                    Write-Warning $diagnostics[$n]
                }
            }
        }
        if ($name.StartsWith('limits-')) { continue }
    }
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
    $required = if ($name -eq 'boxes') { '79','8c','a5','4a','54','7b','7d' }
                else { '7f','50','51','4a','54','73','7a','8f','a2' }
    foreach ($opcode in $required) {
        if ($seen -cnotcontains $opcode) {
            ++$bad
            Write-Warning "$name missing CIL $opcode"
        }
    }
    $events = @(Import-Csv -LiteralPath "$folder/events.csv")
    if ($events.Count -ne $expected.Count) { ++$bad }
    foreach ($event in $events) {
        $request = $expected[[int]$event.request - 1]
        $catch = if ($request -cmatch '^(Null|Wrong|Constructor),') { 1 }
                 elseif ($request -cmatch '^Covariant,') { 3 } else { 0 }
        if ([int]$event.handlers -ne $catch) { ++$bad }
    }
    try {
        Invoke-FrameworkProcess $folder 'lifetime' "$work/lifetime.exe" @($dll,$type)
        $lifetimes = @(Import-Csv "$folder/lifetime.stdout")
        $count = if ($name -eq 'boxes') { 8 } else { 4 }
        if ($lifetimes.Count -ne $count) { ++$bad }
        foreach ($row in $lifetimes) {
            if ($expected -cnotcontains "$($row.method),41,$($row.result)") {
                ++$bad
                Write-Warning "$name stress result mismatch for $($row.method)"
            }
        }
    } catch {
        ++$bad
        Write-Warning $_.Exception.Message
    }
}
if ($bad) { throw "$bad failed checks. See $work/summary.csv and corresponding stderr files." }
