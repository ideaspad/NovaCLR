# PowerShell 7, x64. Compares the internal heap model with .NET 10.
# The NovaCLR test drives handoff/receipt directly, without running managed
# finalizer code or authorizing a public finalization service.
# ./tests/kernel/gc/verify_deferred.ps1 -Kernel <build>/kernel_deferred.exe -Dotnet <dotnet.exe>
param(
    [Parameter(Mandatory)] [string]$Kernel,
    [string]$Dotnet = 'dotnet',
    [string]$OutDir = (Join-Path ([IO.Path]::GetTempPath()) ("nova-deferred-" + [guid]::NewGuid())),
    [ValidateRange(1,100)] [int]$Repeats = 3
)

$ErrorActionPreference = 'Stop'
$driver = (Get-Item -LiteralPath $Kernel).FullName
& "$PSScriptRoot/reference/WaitCases.ps1" -WeakOnly -Dotnet $Dotnet -OutDir $OutDir -Repeats $Repeats
$work = (Get-Item -LiteralPath $OutDir).FullName
Push-Location -LiteralPath $work
try {
    Get-FileHash -Algorithm SHA256 -LiteralPath @($driver, "$PSScriptRoot/deferred_test.cpp", $PSCommandPath) |
        Select-Object Hash, Path | Export-Csv -LiteralPath kernel-hashes.csv
    for ($i = 1; $i -le $Repeats; ++$i) {
        $refExit = [int](Get-Content -LiteralPath "reference-$i.exit" -Raw)
        & $driver > "kernel-$i.txt" 2> "kernel-$i.err"
        $driverExit = $LASTEXITCODE
        Set-Content -LiteralPath "exit-$i.txt" -Value "reference=$refExit kernel=$driverExit"
        if ($refExit -or $driverExit) { throw "Execution failed in run $i. See $work" }
        $expected = @(Get-Content -LiteralPath "reference-$i.txt")
        $observed = @(Get-Content -LiteralPath "kernel-$i.txt")
        if ($expected.Count -ne 16 -or $observed.Count -ne $expected.Count) {
            throw "Missing or extra observation in run $i. See $work"
        }
        for ($j = 0; $j -lt $expected.Count; ++$j) {
            if (![string]::Equals($expected[$j], $observed[$j], [StringComparison]::Ordinal)) {
                throw "Observation $($j + 1) differs in run $i. See $work"
            }
        }
    }
    "Deferred heap OK, 16 observations per run, $Repeats runs. Logs in $work"
} finally {
    Pop-Location
}
