#requires -Version 7.0
# From the MSVC developer shell. Snapshot includes src, include and novaclr.lib.
# ./run.ps1 -Snapshot $build -Upstream $verified -Dotnet $dn -Configuration Release -OutDir $newPath
# Public C and private trace clients are independently linked to the same library.
param(
    [Parameter(Mandatory)][string]$Snapshot,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Upstream,
    [string]$Dotnet = 'dotnet',
    [string]$Compiler = 'cl.exe',
    [string]$ProcessScript = "$PSScriptRoot/../framework/process.ps1",
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [ValidateSet('All','Numbers','Runtime_61629','Runtime_88451','Runtime_61359')][string]$Group = 'All'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. $ProcessScript
if ($Group -ne 'Numbers' -and !$Upstream) { throw 'Specify the verified upstream directory or choose -Group Numbers' }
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
$managed = (New-Item -ItemType Directory -Path "$work/reference").FullName
Write-Host "Numeric $Configuration evidence: $work"
Copy-Item -LiteralPath "$PSScriptRoot/Oracle.cs","$PSScriptRoot/Numbers.cs" -Destination $managed
Copy-Item -LiteralPath "$PSScriptRoot/consumer.c","$PSScriptRoot/trace.cpp" -Destination $work
$options = @($csc,'-nologo','-noconfig','-nostdlib+','-langversion:14','-deterministic+','-warnaserror+',
    "-r:$ref/System.Runtime.dll")
Invoke-FrameworkProcess $managed 'compile-oracle' $dn ($options + @('-target:exe','-optimize+','-out:Oracle.dll',
    "-r:$ref/System.Console.dll","-r:$ref/System.Runtime.InteropServices.dll",'Oracle.cs'))
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$managed/Oracle.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
$images = [ordered]@{}
if ($Group -in 'Numbers','All') {
    foreach ($variant in 'optimized','unoptimized') {
        $opt = if ($variant -eq 'optimized') { '-optimize+' } else { '-optimize-' }
        New-Item -ItemType Directory -Path "$managed/$variant" | Out-Null
        Invoke-FrameworkProcess $managed "compile-$variant" $dn ($options + @('-target:library',$opt,
            "-out:$variant/Numbers.dll",'Numbers.cs'))
        $images[$variant] = @("$variant/Numbers.dll",'Independent.Numbers')
    }
}

# Original product inventory. Pin the compiled artifacts, never alter or
# recompile an upstream method to accommodate the runtime's current limits.
$digests = [ordered]@{
    Runtime_61629='6AD3B4DB27F032A02251F66AE423E53DF4FA603DF510B1F5C192B4109114B8B5'
    Runtime_88451='734081C5A3420BE2BC8F0CDE56D2EEEC59116639E7E01B80ABF6E5A6CB12E519'
    Runtime_61359='D20AC208ADB689954D1499B413EB08048C99F624D3890972D3DDBBFC3E064B69'
}
foreach ($name in $digests.Keys) {
    if ($Group -notin 'All',$name) { continue }
    Copy-Item -LiteralPath "$Upstream/$name.dll" -Destination $managed
    if ((Get-FileHash -LiteralPath "$managed/$name.dll").Hash -ne $digests[$name]) {
        throw "Unverified input $name.dll"
    }
    $images[$name] = @("$name.dll",$name)
}
foreach ($name in $images.Keys) {
    Invoke-FrameworkProcess $managed $name $dn (@('Oracle.dll') + $images[$name])
    $rows = [IO.File]::ReadAllLines("$managed/$name.stdout")
    if ($digests.Contains($name)) {
        if ($rows.Count -ne 1 -or $rows[0] -cne 'TestEntryPoint,-,100') { throw "Invalid upstream oracle for $name" }
    } elseif ($rows.Count -ne (37 * 29)) {
        throw "Missing reference rows for $name"
    }
}
if ($images.Contains('optimized')) {
    if ((Get-FileHash "$managed/optimized.stdout").Hash -ne (Get-FileHash "$managed/unoptimized.stdout").Hash) {
        throw 'Optimization-dependent Microsoft results'
    }
    $answers = [IO.File]::ReadAllLines("$managed/optimized.stdout")
    foreach ($check in 'OrderF,1,808','OrderD,1,808','ReciprocalF,-1,-1','ReciprocalD,-1,-1',
                       'ReciprocalF,0,1','ReciprocalD,0,1','I32D,1,0','I32F,-2,-2147483648') {
        if ($answers -cnotcontains $check) { throw "Missing independent invariant $check" }
    }
}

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
    "$managed/Oracle.dll","$managed/Oracle.cs","$managed/Numbers.cs","$work/consumer.c","$work/trace.cpp")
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
    if (!$digests.Contains($name)) {
        # Count executed CIL, not potential coverage from static disassembly.
        # The pinned compiler uses unordered branches in optimized bodies
        # and comparison operations plus boolean locals in the other build.
        $seen = @(Import-Csv -LiteralPath "$folder/coverage.csv" | ForEach-Object { $_.cil_hex })
        $required = @('22','23','4e','4f','56','57','58','59','5a','5b','5d','65','67','68',
            '69','6a','6b','6c','6d','6e','76','7b','7d','8c','8d','8f','98','99','a0','a1',
            'a5','d1','d2','d3','e0')
        $required += if ($name -eq 'optimized') { @('33','34','35','36','37') }
                     else { @('fe01','fe02','fe03','fe04','fe05') }
        $missing = @($required | Where-Object { $seen -cnotcontains $_ })
        if ($missing.Count) {
            ++$bad
            Write-Warning "Missing CIL execution $name ($($missing -join ', '))"
        }
    }
}
if ($bad) { throw "$bad failed combinations. See $work/summary.csv and corresponding stderr and diff files." }
