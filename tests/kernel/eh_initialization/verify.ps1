#requires -Version 7.2
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet.exe',
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release'
)

$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/../framework/process.ps1"
if (Test-Path -LiteralPath $OutDir) { throw 'Expected a fresh directory' }
$work = (New-Item -ItemType Directory $OutDir).FullName
$source = (Get-Item "$PSScriptRoot/../../../src").FullName
$lib = (Get-Item "$Prefix/lib/novaclr.lib").FullName
$public = (Get-Item "$Prefix/include").FullName
$cl = (Get-Command cl.exe -CommandType Application).Source
$dn = (Get-Command $Dotnet -CommandType Application).Source
$sdk = Split-Path $dn
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$options = @("$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll",'-nologo','-noconfig','-nostdlib+',
             '-langversion:14','-deterministic+','-warnaserror+',"-r:$ref/System.Runtime.dll")
$flags = if ($Configuration -eq 'Release') { @('/MD','/O2') } else { @('/MDd','/Od','/D_ITERATOR_DEBUG_LEVEL=0') }
Copy-Item "$PSScriptRoot/../coverage/csharp/host.c" -Destination $work
Invoke-FrameworkProcess $work 'compile' $cl ($flags + @('/nologo','/std:c11','/utf-8','/W4','/WX',
    "/I$public",'/DFRAMEWORK','/sourceDependencies','consumer.json','host.c','/link',$lib,'bcrypt.lib'))
$headers = (Get-Content -LiteralPath "$work/consumer.json" -Raw | ConvertFrom-Json).Data.Includes
$privateHeaders = $headers | Where-Object { $_.StartsWith("$source\", [StringComparison]::OrdinalIgnoreCase) }
$api = (Get-Item "$Prefix/include/novaclr/api.h").FullName
if ($headers -notcontains $api -or $privateHeaders) { throw 'Incorrect C11 API headers' }
Invoke-FrameworkProcess $work 'driver' $cl ($flags + @('/nologo','/EHsc','/std:c++17','/utf-8','/W4','/WX',
    "/I$source","$PSScriptRoot/observe.cpp",$lib,'bcrypt.lib'))
$files = @($lib,$api,$cl,$dn,$options[0],"$fx/System.Private.CoreLib.dll","$fx/System.Runtime.dll",
    "$PSScriptRoot/observe.cpp","$PSScriptRoot/Cases.cs","$PSScriptRoot/Oracle.cs","$PSScriptRoot/verify.ps1",
    "$PSScriptRoot/../framework/process.ps1","$PSScriptRoot/../coverage/csharp/host.c","$work/host.exe","$work/observe.exe")
$hashes = Get-FileHash -LiteralPath $files
$hashes | Select-Object Hash,Path | Export-Csv -LiteralPath "$work/inputs.csv"

function Invoke-PublicHost([string]$Folder, [string]$Library, [string[]]$Lines) {
    $Lines | Set-Content -LiteralPath "$Folder/requests.txt" -Encoding ascii
    $process = [Diagnostics.Process]::new()
    try {
        $start = $process.StartInfo
        $start.FileName = "$work/host.exe"
        $start.WorkingDirectory = $Folder
        $start.UseShellExecute = $false
        $start.RedirectStandardInput = $true
        $start.RedirectStandardOutput = $true
        $start.RedirectStandardError = $true
        $start.ArgumentList.Add($Library)
        $start.ArgumentList.Add("$fx/System.Private.CoreLib.dll")
        $start.ArgumentList.Add("$fx/System.Runtime.dll")
        if (!$process.Start()) { throw 'Cannot start public runner' }
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        foreach ($line in $Lines) { $process.StandardInput.WriteLine($line) }
        $process.StandardInput.Close()
        $finished = $process.WaitForExit(120000)
        if (!$finished) {
            $process.Kill($true)
            $process.WaitForExit()
        }
        [IO.File]::WriteAllText("$Folder/public.tsv", $stdout.Result)
        [IO.File]::WriteAllText("$Folder/public.err", $stderr.Result)
        if (!$finished -or $process.ExitCode) { throw "Public runner failed ($($process.ExitCode))" }
    } finally {
        $process.Dispose()
    }
}

foreach ($optimize in '+','-') {
    $oracle = (New-Item -ItemType Directory "$work/expected$optimize").FullName
    Invoke-FrameworkProcess $oracle 'cases' $dn ($options + @("-optimize$optimize",'-target:library',
        '-out:Cases.dll',"$PSScriptRoot/Cases.cs"))
    Invoke-FrameworkProcess $oracle 'compiler' $dn ($options + @('-target:exe','-out:Oracle.dll',
        '-r:Cases.dll',"-r:$ref/System.Console.dll","$PSScriptRoot/Oracle.cs"))
    '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"},"rollForward":"Disable"}}' |
        Set-Content -Encoding ascii "$oracle/Oracle.runtimeconfig.json"
    Invoke-FrameworkProcess $oracle 'microsoft' $dn @('Oracle.dll')
    $expected = [IO.File]::ReadAllLines("$oracle/microsoft.stdout")
    $data = [Text.Encoding]::UTF8.GetBytes(($expected -join "`n") + "`n")
    $fingerprint = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($data))
    if ($expected.Count -ne 38 -or
        $fingerprint -cne 'AF2A95057DEDBBCF36C12DABF48D9DD538E4414C3CC42BCB9912BA1F46FFC2EA') {
        throw 'Unexpected Microsoft results'
    }
    $requests = foreach ($row in $expected) {
        $method, $arg, $result = $row.Split(',')
        "Steps.Entry $method $arg"
    }
    $dll = (Get-Item "$oracle/Cases.dll").FullName
    $digest = Get-FileHash -LiteralPath $dll
    $digest | Select-Object Hash,Path | Export-Csv -LiteralPath "$oracle/cases.csv"
    Invoke-PublicHost $oracle $dll $requests
    $publicRows = [IO.File]::ReadAllLines("$oracle/public.tsv")
    if ($publicRows.Count -ne $expected.Count) { throw 'Missing C11 observations' }
    $first = $null
    foreach ($order in 'forward','reverse') {
        foreach ($mode in 'normal','stress') {
            $name = "$order-$mode"
            Invoke-FrameworkProcess $oracle $name "$work/observe.exe" @($dll,$fx,$order,$mode)
            $actual = [IO.File]::ReadAllLines("$oracle/$name.stdout")
            $log = [IO.File]::ReadAllLines("$oracle/$name.stderr")
            $sweeps = @($log | Where-Object { $_ -like 'sweep=*' })
            $origins = @($log | Where-Object { $_ -like 'origin=*' })
            $stops = @($log | Where-Object { $_ -like 'blocked=*' })
            if ($order -eq 'forward') {
                if ($stops.Count -ne 2 -or $stops[0] -cnotmatch '^blocked=RefOrder input=1 after_write=[1-9][0-9]*$' -or
                    $stops[1] -cnotmatch '^blocked=RefOrder input=-1 after_write=[1-9][0-9]*$') {
                    throw "Missing byref interruption counts at $name"
                }
            } elseif ($stops.Count) { throw "Unexpected interruption sweep at $name" }
            $required = if ($order -eq 'forward') { 9 } else { 0 }
            if ($actual.Count -ne $expected.Count -or $origins.Count -ne 2 -or $sweeps.Count -ne $required) {
                throw "Missing internal observations at $name"
            }
            $escaped = 0
            for ($i = 0; $i -lt $expected.Count; ++$i) {
                if (!$actual[$i].StartsWith("$($expected[$i]),steps=", [StringComparison]::Ordinal)) {
                    throw "Mismatch $name on $i, got $($actual[$i]), expected $($expected[$i])"
                }
                $method, $arg, $result = $expected[$i].Split(',')
                $parts = $publicRows[$i].Split([char]9)
                if ($parts.Count -ne 15 -or $parts[0] -cne "Steps.Entry::$method" -or $parts[1] -cne $arg -or
                    $parts[2] -cne 'invoke') { throw "C11 request mismatch at $i" }
                if ($result -ceq 'NullReferenceException') {
                    $site = 'origin={0:X8}+{1:X}' -f [uint32]$parts[6],[uint32]$parts[7]
                    if ($parts[3] -cne '12' -or $parts[4] -cne '-' -or $parts[5] -cne '9' -or
                        [uint64]$parts[9] -eq 0 -or $parts[10] -cne '3' -or $parts[11] -cne '1' -or
                        $parts[12] -cne '1' -or $parts[14] -cne $dll -or $origins[$escaped] -cne $site -or
                        $actual[$i].Split(',')[3] -cne "steps=$($parts[9])") { throw "Wrong C11 escape at $i" }
                    ++$escaped
                } elseif ($parts[3] -cne '0' -or $parts[4] -cne $result) {
                    throw "Unexpected C11 result $($publicRows[$i])"
                }
            }
            $sequence = @($actual -creplace ',stress=[0-9]+,',',')
            if ($first -and (($first -join "`n") -cne ($sequence -join "`n"))) {
                throw "Execution changed with load order or GC at $name"
            }
            $first = $sequence
            Write-Host "$Configuration optimize$optimize $name matched $($expected.Count) with $required budget sweeps"
        }
    }
    if ($digest.Hash -ne (Get-FileHash -LiteralPath $dll).Hash) { throw 'Changed DLL' }
}
foreach ($row in $hashes) {
    if ($row.Hash -ne (Get-FileHash -LiteralPath $row.Path).Hash) { throw "Changed input $($row.Path)" }
}
