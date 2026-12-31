#requires -Version 7.0
# TASK-080 / TEST-080 differential verification for real CoreLib WeakReference,
# WeakReference<T>, WeakGCHandle<T>, GCHandle<T>, DependentHandle, and
# ConditionalWeakTable<TKey, TValue> under explicit internal opt-in mode.
# Keeps ADR-0032 strictly Proposed and verifies default public-host refusal.
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Library,
    [Parameter(Mandatory)][string]$Framework,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if (Test-Path -LiteralPath $OutDir) { throw 'Choose a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$fx = (Get-Item -LiteralPath $Framework).FullName
$root = (Get-Item -LiteralPath $Source).FullName
$lib = (Get-Item -LiteralPath $Library).FullName
$sdk = Split-Path (Split-Path (Split-Path $fx))
$dotnet = Join-Path $sdk 'dotnet.exe'
$csc = Join-Path $sdk 'sdk\10.0.403\Roslyn\bincore\csc.dll'
if (-not (Test-Path -LiteralPath $csc)) {
    $csc = (Get-ChildItem -Path (Join-Path $sdk 'sdk') -Recurse -Filter 'csc.dll' | Select-Object -First 1).FullName
}

$core = Join-Path $fx 'System.Private.CoreLib.dll'
$runtime = Join-Path $fx 'System.Runtime.dll'
$console = Join-Path $fx 'System.Console.dll'
$flags = @('-nologo', '-noconfig', '-nostdlib+', '-langversion:14', '-optimize+', '-deterministic+', '-warnaserror+')

$native = @('/nologo', '/std:c++17', '/W4', '/WX', '/EHsc', '/utf-8', "/I$root/src", "/I$root/include")
if ($Configuration -eq 'Debug') {
    $native += '/MDd', '/Od', '/RTC1', '/D_ITERATOR_DEBUG_LEVEL=0'
} else {
    $native += '/MD', '/O2', '/DNDEBUG'
}

$oracleSource = @'
using System;
using Nova.LifetimeTests;

internal static class CwtOracleMain
{
    private static void Verify(string name, int actual, int expected)
    {
        Console.WriteLine($"{name} {actual}");
        if (actual != expected)
        {
            throw new Exception($"{name}: actual={actual} expected={expected}");
        }
    }

    public static void Main()
    {
        Verify("OrdinaryControl", CwtLifetimeCases.OrdinaryControl(35), 42);
        Verify("WeakGCHandleShortAndLong", CwtLifetimeCases.WeakGCHandleShortAndLong(42), 100601);
        Verify("StrongGCHandleLifecycle", CwtLifetimeCases.StrongGCHandleLifecycle(19), 63);
        Verify("ThrowingCtorAndClone", CwtLifetimeCases.ThrowingCtorAndClone(77), 7);
        Verify("SuppressReRegisterWaitDirect", CwtLifetimeCases.SuppressReRegisterWaitDirect(13), 322);
        Verify("WeakReferenceShortAndLong", CwtLifetimeCases.WeakReferenceShortAndLong(42), 1711);
        Verify("WeakReferenceGenericShortAndLong", CwtLifetimeCases.WeakReferenceGenericShortAndLong(42), 1311);
        Verify("DependentHandleOperations", CwtLifetimeCases.DependentHandleOperations(50), 1163);
        Verify("ConditionalWeakTableBasicAndCycle", CwtLifetimeCases.ConditionalWeakTableBasicAndCycle(7), 2047);
        Verify("ConditionalWeakTableResizeAndFinalize", CwtLifetimeCases.ConditionalWeakTableResizeAndFinalize(3), 11200);
        Verify("PinnedGCHandleDenied", CwtLifetimeCases.PinnedGCHandleDenied(9), 9);
    }
}
'@

Push-Location $work
try {
    & $dotnet $csc @flags -target:library "-r:$core" "-r:$runtime" -out:CwtLifetimeCases.dll "$PSScriptRoot/CwtLifetimeCases.cs"
    if ($LASTEXITCODE -ne 0) { throw "CwtLifetimeCases.cs compilation failed ($LASTEXITCODE)" }

    Set-Content -LiteralPath 'CwtOracleMain.cs' -Value $oracleSource -Encoding utf8
    & $dotnet $csc @flags -target:exe "-r:$core" "-r:$runtime" "-r:$console" -r:CwtLifetimeCases.dll -out:CwtOracleMain.dll CwtOracleMain.cs
    if ($LASTEXITCODE -ne 0) { throw "CwtOracleMain.cs compilation failed ($LASTEXITCODE)" }

    @{
        runtimeOptions = @{
            tfm = 'net10.0'
            rollForward = 'Disable'
            framework = @{ name = 'Microsoft.NETCore.App'; version = '10.0.14' }
        }
    } | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath 'CwtOracleMain.runtimeconfig.json' -Encoding utf8

    & $dotnet CwtOracleMain.dll | Tee-Object -FilePath oracle.txt
    if ($LASTEXITCODE -ne 0) { throw ".NET 10.0.14 reference oracle failed ($LASTEXITCODE)" }

    & cl.exe @native "$PSScriptRoot/cwt_lifetime_test.cpp" $lib bcrypt.lib /Fe:cwt_lifetime.exe
    if ($LASTEXITCODE -ne 0) { throw "cwt_lifetime_test.cpp build failed ($LASTEXITCODE)" }

    & ./cwt_lifetime.exe $fx CwtLifetimeCases.dll | Tee-Object -FilePath observed.txt
    if ($LASTEXITCODE -ne 0) { throw "cwt_lifetime.exe failed ($LASTEXITCODE)" }

    Get-FileHash -LiteralPath $lib, 'CwtLifetimeCases.dll', 'CwtOracleMain.dll', 'cwt_lifetime.exe',
        'oracle.txt', 'observed.txt', $core, $runtime,
        (Join-Path $fx 'System.Collections.dll') |
        Export-Csv -LiteralPath hashes.csv
} finally {
    Pop-Location
}
