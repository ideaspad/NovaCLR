#requires -Version 7.0
# From an x64 MSVC developer shell, using tests/kernel/reference/verify.ps1 inputs:
# ./tests/kernel/calls/run.ps1 -Prefix $install -Cases $cases -Probe $probe -Dotnet $dn -OutDir $newPath -Configuration Release
# The script stops on nonzero exit, timeout or mismatch and preserves the failing process output.
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$Cases,
    [Parameter(Mandatory)][string]$Probe,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [string]$Compiler = 'cl.exe',
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$cl = (Get-Command $Compiler -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$header = (Get-Item -LiteralPath "$Prefix/include/novaclr/api.h").FullName
$include = Split-Path -Parent (Split-Path -Parent $header)
$lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
Write-Host "Calls R2 $Configuration evidence: $work"

function Invoke-CallsProcess([string]$Name, [string]$Tool, [string[]]$Options) {
    $p = [Diagnostics.Process]::new()
    try {
        $p.StartInfo.FileName = $Tool
        $p.StartInfo.WorkingDirectory = $work
        $p.StartInfo.UseShellExecute = $false
        $p.StartInfo.RedirectStandardOutput = $true
        $p.StartInfo.RedirectStandardError = $true
        foreach ($arg in $Options) { $p.StartInfo.ArgumentList.Add($arg) }
        if (!$p.Start()) { throw "Cannot launch $Name" }
        $output = $p.StandardOutput.ReadToEndAsync()
        $errors = $p.StandardError.ReadToEndAsync()
        $done = $p.WaitForExit(60000)
        if (!$done) { $p.Kill($true); $p.WaitForExit() }
        [IO.File]::WriteAllText("$work/$Name.stdout", $output.Result)
        [IO.File]::WriteAllText("$work/$Name.stderr", $errors.Result)
        [pscustomobject]@{
            Name = $Name; Tool = [IO.Path]::GetFileName($Tool); ExitCode = $p.ExitCode; TimedOut = !$done
            Arguments = @($Options | ForEach-Object {
                $_.Replace($sdk, '<sdk>').Replace($include, '<include>').Replace($lib, '<lib>')
            })
        } | ConvertTo-Json -Compress | Add-Content -LiteralPath "$work/commands.jsonl" -Encoding utf8
        if (!$done -or $p.ExitCode -ne 0) {
            throw "$Name failed ($($p.ExitCode)), timed out=$(!$done). See $work/$Name.stdout and .stderr"
        }
    } finally {
        $p.Dispose()
    }
}

# Identity and signature evidence in docs/evidence/kernel-contracts.md section 6.
Copy-Item -LiteralPath $Cases -Destination "$work/KernelCases.dll"
Copy-Item -LiteralPath $Probe -Destination "$work/Probe.dll"
if ((Get-FileHash -LiteralPath "$work/KernelCases.dll").Hash -ne
    '8D3B4D87A0B0453BF96A4BE896D2E06485EB28954AEE5F1538C9AAEBD1C148D3' -or
    (Get-FileHash -LiteralPath "$work/Probe.dll").Hash -ne
    '414730B3F91719F40DF318CA80E2D18C9ABE6A8E97D475E565A2ED1C68581C95') {
    throw 'Rebuild the original fixtures with tests/kernel/reference/verify.ps1'
}
foreach ($name in 'Calls.cs', 'Provider.cs', 'Forward.cs', 'Oracle.cs', 'calls.c') {
    Copy-Item -LiteralPath "$PSScriptRoot/$name" -Destination $work
}
New-Item -ItemType Directory -Path "$work/forward","$work/cycle","$work/changed","$work/back",
    "$work/unsupported","$work/spin" | Out-Null
$options = @($csc, '-nologo', '-noconfig', '-nostdlib+', '-langversion:14',
             '-optimize+', '-deterministic+', '-warnaserror+', "-r:$ref/System.Runtime.dll")
$library = $options + '-target:library'
Invoke-CallsProcess 'provider' $dn ($library + @('-out:Provider.dll', 'Provider.cs'))
Invoke-CallsProcess 'client' $dn ($library + @('-out:Calls.dll', '-r:Provider.dll', 'Calls.cs'))
Invoke-CallsProcess 'destination' $dn ($library + @('-out:Destination.dll', '-define:MOVED', 'Provider.cs'))
Invoke-CallsProcess 'forward' $dn ($library + @('-out:forward/Provider.dll', '-r:Destination.dll', 'Forward.cs'))
Invoke-CallsProcess 'back-reference' $dn ($library + @('-out:back/Provider.dll', '-define:BACK_REFERENCE',
    '-r:Calls.dll', 'Provider.cs'))
Invoke-CallsProcess 'oracle' $dn ($options + @('-target:exe', '-out:Oracle.dll', '-r:KernelCases.dll',
    '-r:Probe.dll', '-r:Calls.dll', '-r:Provider.dll', "-r:$ref/System.Console.dll",
    "-r:$ref/System.Runtime.InteropServices.dll", 'Oracle.cs'))
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$work/Oracle.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
foreach ($file in 'KernelCases.dll', 'Probe.dll', 'Calls.dll', 'Destination.dll', 'Oracle.dll', 'Oracle.runtimeconfig.json') {
    Copy-Item -LiteralPath "$work/$file" -Destination "$work/forward"
    Copy-Item -LiteralPath "$work/$file" -Destination "$work/back"
}
Invoke-CallsProcess 'ms-direct' $dn @('./Oracle.dll', 'direct')
Invoke-CallsProcess 'ms-forwarded' $dn @('./forward/Oracle.dll', 'forwarded')
Invoke-CallsProcess 'ms-back' $dn @('./back/Oracle.dll', 'back')
Invoke-CallsProcess 'ms-fresh' $dn @('./Oracle.dll', 'fresh')
# Build the invalid replacements only after all valid Microsoft routes have exited.
Invoke-CallsProcess 'cycle' $dn ($library + @('-out:cycle/Destination.dll', '-r:Provider.dll', 'Forward.cs'))
Invoke-CallsProcess 'wrong-version' $dn ($library + @('-out:changed/Provider.dll', '-define:WRONG_VERSION', 'Provider.cs'))
foreach ($target in 'Provider', 'Destination') {
    Invoke-CallsProcess "unsupported-$target" $dn ($library + @("-out:unsupported/$target.dll",
        '-define:UNSUPPORTED_BODY', 'Provider.cs'))
    Invoke-CallsProcess "spin-$target" $dn ($library + @("-out:spin/$target.dll", '-define:SPIN', 'Provider.cs'))
}

$mode = if ($Configuration -eq 'Debug') { @('/MDd','/Od') } else { @('/MD','/O2') }
Invoke-CallsProcess 'consumer' $cl (@('/nologo','/TC','/std:c11','/W4','/WX','/utf-8') +
    $mode + @('/sourceDependencies', 'consumer-deps.json', '/I', $include, 'calls.c', '/Fe:calls.exe', '/link', $lib, 'bcrypt.lib'))
$headers = (Get-Content -LiteralPath "$work/consumer-deps.json" -Raw | ConvertFrom-Json).Data.Includes
if ($headers -notcontains $header) { throw 'Compiler did not consume the supplied installed header' }
$files = @(Get-ChildItem -LiteralPath $work -Recurse -File | Where-Object Extension -in '.dll','.cs','.c','.exe')
Get-FileHash -Algorithm SHA256 -LiteralPath ($files.FullName + @($header, $lib, $cl, $csc, $PSCommandPath,
    "$work/Oracle.runtimeconfig.json", "$sdk/shared/Microsoft.NETCore.App/10.0.14/System.Private.CoreLib.dll")) |
    Select-Object Hash, @{Name='File'; Expression={
        if ($_.Path.StartsWith("$work\")) { [IO.Path]::GetRelativePath($work, $_.Path) }
        else { [IO.Path]::GetFileName($_.Path) }
    }} | Export-Csv -LiteralPath "$work/hashes.csv"

foreach ($route in 'direct', 'forwarded', 'back') {
    Invoke-CallsProcess $route "$work/calls.exe" @($route)
    $oracle = [IO.File]::ReadAllText("$work/ms-$route.stdout") + [IO.File]::ReadAllText("$work/ms-fresh.stdout")
    if ([IO.File]::ReadAllText("$work/$route.stdout") -cne $oracle) {
        throw "Compare $route.stdout with ms-$route.stdout and ms-fresh.stdout"
    }
    Write-Host "NovaCLR R2 $route OK. 18 results, limits, dependency and cross-image failures checked."
}
