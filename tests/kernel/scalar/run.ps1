#requires -Version 7.0
# Run from the repository root in an x64 MSVC developer shell.
# ./tests/kernel/scalar/run.ps1 -Prefix $installed -Dotnet $dotnet -Cases "$fixture/original/KernelCases.dll" -Probe "$fixture/Probe.dll" -OutDir $newPath
# Inputs come from tests/kernel/reference/verify.ps1. Pass -Configuration Release
# for a Release install. A failing process, timeout, or mismatch stops the run.
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$Cases,
    [Parameter(Mandatory)][string]$Probe,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [string]$Compiler = 'cl.exe',
    [ValidateSet('Debug','Release')][string]$Configuration = 'Debug'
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
if (Test-Path -LiteralPath $OutDir) { throw 'A new output directory is required' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
Write-Host "Scalar R1 $Configuration evidence: $work"

function Invoke-ScalarProcess([string]$Name, [string]$Executable, [string[]]$Arguments) {
    $process = [Diagnostics.Process]::new()
    try {
        $start = $process.StartInfo
        $start.FileName = $Executable
        $start.WorkingDirectory = $work
        $start.UseShellExecute = $false
        $start.RedirectStandardOutput = $true
        $start.RedirectStandardError = $true
        foreach ($item in $Arguments) { $start.ArgumentList.Add($item) }
        if (!$process.Start()) { throw "Cannot launch $Name" }
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        $finished = $process.WaitForExit(60000)
        if (!$finished) {
            $process.Kill($true)
            $process.WaitForExit()
        }
        [IO.File]::WriteAllText("$work/$Name.stdout", $stdout.Result)
        [IO.File]::WriteAllText("$work/$Name.stderr", $stderr.Result)
        $record = [pscustomobject]@{
            Name = $Name; Tool = [IO.Path]::GetFileName($Executable)
            Arguments = @($Arguments | ForEach-Object {
                $_.Replace($sdk, '<sdk>').Replace($include, '<include>').Replace($lib, '<lib>')
            })
            ExitCode = $process.ExitCode; TimedOut = !$finished
        }
        $record | ConvertTo-Json -Compress | Add-Content -LiteralPath "$work/commands.jsonl" -Encoding utf8
        if (!$finished -or $process.ExitCode -ne 0) {
            throw "$Name failed ($($process.ExitCode)), timed out=$(!$finished). See $work/$Name.stdout and .stderr"
        }
    } finally {
        $process.Dispose()
    }
}

# Pin the exact inputs documented in docs/evidence/kernel-contracts.md section 6.
# All consumers use the verified copies, never the caller's mutable files.
Copy-Item -LiteralPath $Cases -Destination "$work/KernelCases.dll"
Copy-Item -LiteralPath $Probe -Destination "$work/Probe.dll"
if ((Get-FileHash -LiteralPath "$work/KernelCases.dll" -Algorithm SHA256).Hash -ne
    '8D3B4D87A0B0453BF96A4BE896D2E06485EB28954AEE5F1538C9AAEBD1C148D3' -or
    (Get-FileHash -LiteralPath "$work/Probe.dll" -Algorithm SHA256).Hash -ne
    '414730B3F91719F40DF318CA80E2D18C9ABE6A8E97D475E565A2ED1C68581C95') {
    throw 'Input digest mismatch. Rebuild the original fixtures with tests/kernel/reference/verify.ps1.'
}
foreach ($file in 'Choices.cs', 'Absent.cs', 'Oracle.cs', 'scalar.c') {
    Copy-Item -LiteralPath "$PSScriptRoot/$file" -Destination $work
}

# The missing dependency is available to csc only, outside the run directory.
$compile = @($csc, '-nologo', '-noconfig', '-nostdlib+', '-langversion:14',
             '-optimize+', '-deterministic+', '-warnaserror+', "-r:$ref/System.Runtime.dll")
New-Item -ItemType Directory -Path "$work/compiler" | Out-Null
Invoke-ScalarProcess 'absent' $dn ($compile + @('-target:library', '-out:compiler/Absent.dll', 'Absent.cs'))
Invoke-ScalarProcess 'choices' $dn ($compile + @('-target:library', '-out:Choices.dll',
    '-r:compiler/Absent.dll', 'Choices.cs'))
# The exact per-IL budget assertions depend on the 10.0.403 Release code for
# Swap and Forever. Check their bodies before relying on offsets or counts.
$choicesImage = [IO.File]::ReadAllBytes("$work/Choices.dll")
if ([BitConverter]::ToString($choicesImage, 0x284, 26) -ne
    '19-0A-1D-0B-2B-09-06-07-0A-0B-02-17-59-10-00-02-16-30-F3-1F-0A-06-5A-07-58-2A' -or
    [BitConverter]::ToString($choicesImage, 0x29e, 3) -ne '0A-2B-FE') {
    throw 'Swap or Forever changed. Inspect the compiled fixture and verify the original IL step counts.'
}
Invoke-ScalarProcess 'oracle-build' $dn ($compile + @('-target:exe', '-out:Oracle.dll', '-r:KernelCases.dll',
    '-r:Probe.dll', '-r:Choices.dll', "-r:$ref/System.Console.dll", "-r:$ref/System.Runtime.InteropServices.dll", 'Oracle.cs'))
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$work/Oracle.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
Invoke-ScalarProcess 'microsoft' $dn @('./Oracle.dll')

# Each negative test starts from a separate copy. The Microsoft process has
# already exited and will never receive a modified input.
$original = [IO.File]::ReadAllBytes("$work/KernelCases.dll")
if ($original.Length -ne 4608 -or $original[0x5f4] -ne 0x72 -or $original[0x5f5] -ne 1 -or
    $original[0x254] -ne 0x0a) { throw 'Unexpected MethodDef or Clamp coordinates' }
[IO.File]::WriteAllBytes("$work/truncated.dll", $original[0..0x24f])
$badName = $original.Clone()
$badName[0x5f4] = 0xff
$badName[0x5f5] = 0xff
[IO.File]::WriteAllBytes("$work/bad-name.dll", $badName)
$target = $original.Clone()
$target[0x254] = 2
[IO.File]::WriteAllBytes("$work/bad-target.dll", $target)
$merge = $original.Clone()
$merge[0x254] = 3
[IO.File]::WriteAllBytes("$work/bad-merge.dll", $merge)

$mode = if ($Configuration -eq 'Debug') { @('/MDd','/Od') } else { @('/MD','/O2') }
Invoke-ScalarProcess 'consumer-build' $cl (@('/nologo','/TC','/std:c11','/W4','/WX','/utf-8') +
    $mode + @('/sourceDependencies', 'consumer-deps.json', '/I', $include, 'scalar.c', '/Fe:scalar.exe', '/link', $lib, 'bcrypt.lib'))
$headers = (Get-Content -LiteralPath "$work/consumer-deps.json" -Raw | ConvertFrom-Json).Data.Includes
if ($headers -notcontains $header) { throw 'Compiler did not consume the supplied installed header' }
$files = @(Get-ChildItem -LiteralPath $work -File | Where-Object Extension -in '.dll','.cs','.c','.exe')
Get-FileHash -Algorithm SHA256 -LiteralPath ($files.FullName + @($header, $lib, $csc, $cl, $PSCommandPath,
    "$work/compiler/Absent.dll", "$work/Oracle.runtimeconfig.json", "$sdk/shared/Microsoft.NETCore.App/10.0.14/System.Private.CoreLib.dll")) |
    Select-Object Hash, @{Name='File'; Expression={[IO.Path]::GetFileName($_.Path)}} | Export-Csv -LiteralPath "$work/hashes.csv"

$oracle = Get-Content -LiteralPath "$work/microsoft.stdout" -Raw
foreach ($order in 'forward', 'reverse') {
    Invoke-ScalarProcess $order "$work/scalar.exe" @($order)
    $actual = Get-Content -LiteralPath "$work/$order.stdout" -Raw
    if ($actual -cne $oracle) { throw "Result mismatch for $order. Compare $order.stdout and microsoft.stdout." }
    Write-Host "NovaCLR R1 $order OK, 15 results match .NET 10.0.14. Failures and locations in $order.stderr"
}
