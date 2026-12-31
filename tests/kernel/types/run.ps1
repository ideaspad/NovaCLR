#requires -Version 7.0
<#
.SYNOPSIS
Run the R2 declaration and closed-instance checks on Windows x64.
.DESCRIPTION
Use an x64 MSVC developer shell and .NET SDK 10.0.403. Internal C++ tests
require the exact private headers that produced the library. This is not
a public C ABI test. Prefix selects an installation made from this checkout.
Snapshot selects a separate directory containing both src/ and novaclr.lib.
Both modes build only test drivers and compile-only C# fixtures. No production
source is compiled by this script. The ungranted framework check requires
the pinned win-x64 10.0.14 package and expects short-token binding to fail.

Use new directories. On failure inspect failure.txt, commands.jsonl and the
failing step's stdout/stderr. Negative checks are recorded in each test log.
Only a successful run produces result.json. Retain the failing directory.
.EXAMPLE
$dn = (Get-Command dotnet -CommandType Application | Select-Object -First 1).Source
$inputs = Join-Path $env:TEMP ([guid]::NewGuid())
./tests/kernel/reference/verify.ps1 -Dotnet $dn -OutDir $inputs
./tests/kernel/types/run.ps1 -Prefix $install -Configuration Debug -Dotnet $dn -Cases "$inputs/original/KernelCases.dll" -Probe "$inputs/Probe.dll" -OutDir (Join-Path $env:TEMP ([guid]::NewGuid()))
#>
[CmdletBinding(DefaultParameterSetName = 'Installed')]
param(
    [Parameter(Mandatory, ParameterSetName = 'Installed')][string]$Prefix,
    [Parameter(Mandatory, ParameterSetName = 'Snapshot')][string]$Snapshot,
    [Parameter(Mandatory)][string]$Cases,
    [Parameter(Mandatory)][string]$Probe,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [string]$Compiler = 'cl.exe',
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$mode = $PSCmdlet.ParameterSetName
Write-Host "Type checks $mode $Configuration in $work"

function Invoke-TypeCheck([string]$Name, [string]$Tool, [string[]]$Options, [int]$Expected = 0) {
    $p = [Diagnostics.Process]::new()
    try {
        $p.StartInfo.FileName = $Tool
        $p.StartInfo.WorkingDirectory = $work
        $p.StartInfo.UseShellExecute = $false
        $p.StartInfo.RedirectStandardOutput = $true
        $p.StartInfo.RedirectStandardError = $true
        foreach ($option in $Options) { $p.StartInfo.ArgumentList.Add($option) }
        if (!$p.Start()) { throw "Cannot start $Name" }
        $stdout = $p.StandardOutput.ReadToEndAsync()
        $stderr = $p.StandardError.ReadToEndAsync()
        $done = $p.WaitForExit(90000)
        if (!$done) { $p.Kill($true); $p.WaitForExit() }
        [IO.File]::WriteAllText("$work/$Name.stdout", $stdout.Result)
        [IO.File]::WriteAllText("$work/$Name.stderr", $stderr.Result)
        [pscustomobject]@{
            Name = $Name
            Tool = $Tool
            Arguments = $Options
            ExitCode = $p.ExitCode
            Expected = $Expected
            TimedOut = !$done
        } | ConvertTo-Json -Compress | Add-Content -LiteralPath "$work/commands.jsonl"
        if (!$done -or $p.ExitCode -ne $Expected) {
            throw "$Name failed. Exit $($p.ExitCode), expected $Expected. See $Name.stdout and $Name.stderr"
        }
    } finally {
        $p.Dispose()
    }
}

function Copy-TypeInput([string]$Path, [string]$Name, [string]$Hash) {
    Copy-Item -LiteralPath $Path -Destination "$work/$Name"
    if ((Get-FileHash -LiteralPath "$work/$Name" -Algorithm SHA256).Hash -ne $Hash) {
        throw "Unexpected $Name SHA-256. Use the locked .NET 10.0.14 package and reference/verify.ps1 inputs."
    }
}

try {
    $dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
    $cl = (Get-Command $Compiler -CommandType Application | Select-Object -First 1).Source
    $shell = (Get-Process -Id $PID).Path
    $sdk = Split-Path -Parent $dn
    $fx = Join-Path $sdk 'shared/Microsoft.NETCore.App/10.0.14'
    $csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
    $ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0/System.Runtime.dll'
    if ($mode -eq 'Installed') {
        $src = (Get-Item -LiteralPath "$PSScriptRoot/../../../src").FullName
        $lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
    } else {
        $src = (Get-Item -LiteralPath "$Snapshot/src").FullName
        $lib = (Get-Item -LiteralPath "$Snapshot/novaclr.lib").FullName
    }
    Copy-TypeInput $Cases 'KernelCases.dll' '8D3B4D87A0B0453BF96A4BE896D2E06485EB28954AEE5F1538C9AAEBD1C148D3'
    Copy-TypeInput $Probe 'Probe.dll' '414730B3F91719F40DF318CA80E2D18C9ABE6A8E97D475E565A2ED1C68581C95'
    Copy-TypeInput "$fx/System.Private.CoreLib.dll" 'System.Private.CoreLib.dll' '69D56E12535D3A8F2F8F89AC8F97577E6DC788D26F2E7B69BE8FB5F6FF17FF28'
    Copy-TypeInput "$fx/System.Runtime.dll" 'System.Runtime.dll' 'D6B4189C8E9AFCE3629B27C902C198A54AD3A355EC8409D3880B3B68FB1CF445'
    foreach ($name in 'forwarders', 'instances') {
        Invoke-TypeCheck $name $shell @('-NoProfile', '-NonInteractive', '-File',
            "$PSScriptRoot/$name.ps1", '-Dotnet', $dn, '-OutDir', "$work/$name")
    }

    $flags = @('/nologo', '/std:c++17', '/W4', '/WX', '/utf-8', '/EHsc', '/I', $src)
    if ($Configuration -eq 'Debug') { $flags += '/MDd','/D_ITERATOR_DEBUG_LEVEL=0', '/Od', '/RTC1' }
    else { $flags += '/MD', '/O2', '/DNDEBUG' }
    $headers = @()
    foreach ($test in 'binding', 'instantiation') {
        $name = $test + '_test'
        Copy-Item -LiteralPath "$PSScriptRoot/$name.cpp" -Destination $work
        Invoke-TypeCheck "compile-$test" $cl ($flags + @('/sourceDependencies', "$name.json",
            "$name.cpp", "/Fe:$name.exe", '/link', '/MACHINE:X64', $lib, 'bcrypt.lib'))
        $includes = (Get-Content -Raw -LiteralPath "$work/$name.json" | ConvertFrom-Json).Data.Includes
        $header = (Get-Item -LiteralPath "$src/types/$test.h").FullName
        if ($includes -notcontains $header) { throw "Compiler did not consume $header" }
        $headers += $includes | Where-Object { $_.StartsWith("$src\", [StringComparison]::OrdinalIgnoreCase) }
    }
    $files = Get-ChildItem -LiteralPath $work -File -Recurse | Where-Object Extension -in '.dll','.cs','.cpp','.exe'
    $paths = $files.FullName + @($lib, $cl, $csc, $ref, $PSCommandPath,
        "$PSScriptRoot/forwarders.ps1", "$PSScriptRoot/instances.ps1") + ($headers | Sort-Object -Unique)
    Get-FileHash -LiteralPath $paths -Algorithm SHA256 | Select-Object Hash, @{Name='File'; Expression={
        if ($_.Path.StartsWith("$work\")) { [IO.Path]::GetRelativePath($work, $_.Path) }
        elseif ($_.Path.StartsWith("$src\", [StringComparison]::OrdinalIgnoreCase)) {
            'src/' + [IO.Path]::GetRelativePath($src, $_.Path).Replace('\', '/')
        }
        elseif ($_.Path -eq $ref) { 'ref/System.Runtime.dll' }
        else { [IO.Path]::GetFileName($_.Path) }
    }} | Export-Csv -LiteralPath "$work/hashes.csv"

    Invoke-TypeCheck 'binding' "$work/binding_test.exe" @('KernelCases.dll', 'Probe.dll', 'forwarders', '.')
    $driver = "$work/instantiation_test.exe"
    Invoke-TypeCheck 'instantiation' $driver @('KernelCases.dll', 'Probe.dll')
    $cross = @('--cross', 'instances/Host.dll', 'instances/Library.dll')
    Invoke-TypeCheck 'cross' $driver $cross
    Invoke-TypeCheck 'duplicate' $driver @('--cross', 'instances/Host.dll', 'instances/Host.dll') 1
    if ([IO.File]::ReadAllText("$work/duplicate.stderr") -notmatch 'token 20000001: Duplicate assembly identity') {
        throw 'Duplicate dependency did not fail at the Assembly definition'
    }
    Invoke-TypeCheck 'recovery' $driver $cross
    if ([IO.File]::ReadAllText("$work/recovery.stdout") -cne [IO.File]::ReadAllText("$work/cross.stdout")) {
        throw 'Cross-assembly rerun produced different output'
    }
    $counts = [ordered]@{}
    foreach ($step in 'binding', 'instantiation', 'cross') {
        $counts[$step] = @(Select-String -LiteralPath "$work/$step.stdout" -Pattern '^Expected rejection ').Count
        if (!$counts[$step]) { throw "Missing negative checks in $step" }
    }
    [pscustomobject]@{
        Mode = $mode
        Configuration = $Configuration
        LibrarySHA256 = (Get-FileHash -LiteralPath $lib).Hash
        ExpectedRejections = $counts
        DuplicateExit = 1
        CrossRerunIdentical = $true
    } | ConvertTo-Json | Set-Content -LiteralPath "$work/result.json"
    Write-Host "Type checks passed for $mode $Configuration"
} catch {
    $_.Exception.Message | Set-Content -LiteralPath "$work/failure.txt"
    throw
}
