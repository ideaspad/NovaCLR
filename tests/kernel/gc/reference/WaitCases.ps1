# Microsoft .NET 10.0.14 x64 reference only. No NovaCLR candidate is loaded.
# pwsh -File tests/kernel/gc/reference/WaitCases.ps1 -Dotnet <dotnet.exe> -Repeats 30
param(
    [string]$Dotnet = 'dotnet',
    [string]$OutDir = (Join-Path ([IO.Path]::GetTempPath()) ("nova-gc-reference-" + [guid]::NewGuid())),
    [ValidateRange(1,100)] [int]$Repeats = 3,
    [switch]$WeakOnly
)

$ErrorActionPreference = 'Stop'
$exe = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$root = Split-Path -Parent $exe
$core = Join-Path $root 'shared/Microsoft.NETCore.App/10.0.14/System.Private.CoreLib.dll'
if ((Get-FileHash -LiteralPath $core).Hash -ne '69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28') {
    throw 'Use the pinned .NET 10.0.14 Windows x64 implementation'
}
if (Test-Path -LiteralPath $OutDir) {
    throw 'Use a new output directory'
}
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$csc = Join-Path $root 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $root 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$refs = Get-ChildItem -LiteralPath $ref -Filter '*.dll' | Sort-Object Name | ForEach-Object { '-r:' + $_.FullName }
$options = @('-nologo', '-noconfig', '-nostdlib+', '-langversion:14', '-optimize+',
             '-deterministic+', '-warnaserror+', '-target:exe')
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'

function Invoke-GcReferenceProcess([string]$Program, [string]$Log, [int]$Mode = -1) {
    $start = [Diagnostics.ProcessStartInfo]::new($exe)
    $start.ArgumentList.Add("$work/$Program.dll")
    if ($Mode -ge 0) { $start.ArgumentList.Add([string]$Mode) }
    $start.WorkingDirectory = $work
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardError = $true
    $start.RedirectStandardOutput = $true
    $process = [Diagnostics.Process]::Start($start)
    try {
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        $completed = $process.WaitForExit(60000)
        if (!$completed) {
            $process.Kill()
            $process.WaitForExit()
        }
        [IO.File]::WriteAllText("$work/$Log.txt", $stdout.Result)
        [IO.File]::WriteAllText("$work/$Log.err", $stderr.Result)
        Set-Content -LiteralPath "$work/$Log.exit" -Value $process.ExitCode
        if (!$completed) { throw "Timed out. See $work/$Log.txt" }
        if ($process.ExitCode -or $stderr.Result) { throw "Execution failed. See $work/$Log.err" }
    } finally {
        $process.Dispose()
    }
}

$programs = @('WeakReferenceCases')
if (!$WeakOnly) { $programs += 'WaitCases' }
$inputs = @($exe, $core, $csc, $PSCommandPath)
Push-Location -LiteralPath $work
try {
    foreach ($program in $programs) {
        Copy-Item -LiteralPath "$PSScriptRoot/$program.cs" -Destination $work
        & $exe $csc @options @refs "-out:$program.dll" "$program.cs" *> "$program-compiler.log"
        if ($LASTEXITCODE) { throw "Reference compilation failed. See $work/$program-compiler.log" }
        Set-Content -LiteralPath "$program.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
        $inputs += @("$program.cs", "$program.dll", "$program.runtimeconfig.json")
    }
    Get-FileHash -Algorithm SHA256 -LiteralPath $inputs |
        Select-Object Hash, Path | Export-Csv -LiteralPath hashes.csv

    for ($i = 1; $i -le $Repeats; ++$i) {
        Invoke-GcReferenceProcess WeakReferenceCases "reference-$i"
        $rows = @(Get-Content -LiteralPath "reference-$i.txt")
        if ($rows.Count -ne 16) { throw "Expected 16 weak observations. See $work/reference-$i.txt" }
        if ($i -eq 1) { $baseline = $rows }
        for ($j = 0; $j -lt $rows.Count; ++$j) {
            if (![string]::Equals($baseline[$j], $rows[$j], [StringComparison]::Ordinal)) {
                throw "Unstable weak observation $($j + 1). See $work/reference-$i.txt"
            }
        }
        if (!$WeakOnly) {
            foreach ($mode in 0..2) {
                Invoke-GcReferenceProcess WaitCases "wait-$i-$mode" $mode
                if (@(Get-Content -LiteralPath "wait-$i-$mode.txt").Count -ne 2) {
                    throw "Missing wait observations. See $work/wait-$i-$mode.txt"
                }
            }
        }
    }
    ".NET reference only, $Repeats runs per program and mode, $($programs -join ', '). Logs in $work"
} finally {
    Pop-Location
}
