#requires -Version 7.0
# Windows x64, PowerShell 7, SDK 10.0.403 and C11-capable MSVC developer shell.
# ./tests/kernel/novel/run.ps1 -Prefix $install -Dotnet $dn -OutDir $newPath -Configuration Release -Case Nested
# Use -ReferenceOnly instead of -Prefix to produce the independent DLL and oracle.
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Prefix,
    [string]$Dotnet = 'dotnet',
    [string]$Compiler = 'cl.exe',
    [ValidateSet('Debug','Release')][string]$Configuration = 'Debug',
    [ValidateSet('All','R3','R4','R5','Spacing','Nested','Snapshot','Alternate','Search','Range','Walk')]
    [string]$Case = 'All',
    [switch]$ReferenceOnly
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/../framework/process.ps1"
if (!$ReferenceOnly -and !$Prefix) { throw 'Specify an installed -Prefix or use -ReferenceOnly' }
if (Test-Path -LiteralPath $OutDir) { throw 'A new output directory is required' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
Write-Host "Novel inputs and evidence: $work"
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$fx = Join-Path $sdk 'shared/Microsoft.NETCore.App/10.0.14'
foreach ($source in 'Novel.cs','Oracle.cs','novel.c') {
    Copy-Item -LiteralPath "$PSScriptRoot/$source" -Destination $work
}
$options = @($csc, '-nologo', '-noconfig', '-nostdlib+', '-langversion:14', '-optimize+',
    '-deterministic+', '-warnaserror+', "-r:$ref/System.Runtime.dll", "-r:$ref/System.Collections.dll")
Invoke-FrameworkProcess $work 'fixture' $dn ($options + @('-target:library','-out:Novel.dll','Novel.cs'))
Invoke-FrameworkProcess $work 'oracle' $dn ($options + @('-target:exe','-out:Oracle.dll','-r:Novel.dll',
    "-r:$ref/System.Console.dll", "-r:$ref/System.Runtime.InteropServices.dll", 'Oracle.cs'))
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$work/Oracle.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
Invoke-FrameworkProcess $work 'microsoft' $dn @('./Oracle.dll')
$rows = @(Import-Csv -LiteralPath "$work/microsoft.stdout")
if ($rows.Count -ne 15) { throw 'Incomplete Microsoft reference' }
$framework = @('System.Private.CoreLib.dll', 'System.Runtime.dll', 'System.Collections.dll')
foreach ($name in $framework) { Copy-Item -LiteralPath "$fx/$name" -Destination $work }
$files = @(Get-ChildItem -LiteralPath $work -File | Where-Object Extension -in '.dll','.cs','.c')
Get-FileHash -LiteralPath ($files.FullName + @($PSCommandPath, $csc, "$work/Oracle.runtimeconfig.json",
    "$PSScriptRoot/../framework/process.ps1")) |
    Select-Object Hash, @{Name='File';Expression={[IO.Path]::GetFileName($_.Path)}} |
    Export-Csv -LiteralPath "$work/inputs.csv"
if ($ReferenceOnly) {
    Write-Host 'Microsoft .NET 10.0.14 only. 15 results match the independent hand calculations.'
    return
}

$cl = (Get-Command $Compiler -CommandType Application | Select-Object -First 1).Source
$header = (Get-Item -LiteralPath "$Prefix/include/novaclr/api.h").FullName
$include = Split-Path -Parent (Split-Path -Parent $header)
$lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
$mode = if ($Configuration -eq 'Debug') { @('/MDd','/Od') } else { @('/MD','/O2') }
Invoke-FrameworkProcess $work 'consumer' $cl (@('/nologo','/TC','/std:c11','/W4','/WX','/utf-8') +
    $mode + @('/sourceDependencies', 'consumer-deps.json', '/I', $include, 'novel.c', '/Fe:novel.exe', '/link', $lib, 'bcrypt.lib'))
$headers = (Get-Content -LiteralPath "$work/consumer-deps.json" -Raw | ConvertFrom-Json).Data.Includes
if ($headers -notcontains $header) { throw 'Installed header missing from compiler inputs' }
Get-FileHash -LiteralPath @($header, $lib, $cl, "$work/novel.exe") |
    Select-Object Hash, @{Name='File';Expression={[IO.Path]::GetFileName($_.Path)}} |
    Export-Csv -LiteralPath "$work/consumer.csv"

# Isolate methods, not iterations. A failed method must remain a failure even
# when a later method succeeds. Keep each original failure transcript.
$groups = [ordered]@{ R3=@('Spacing','Nested','Snapshot'); R4=@('Alternate','Search'); R5=@('Range','Walk') }
$methods = if ($Case -eq 'All') { $groups.R3 + $groups.R4 + $groups.R5 }
           elseif ($groups.Contains($Case)) { $groups[$Case] }
           else { $Case }
$failures = @()
foreach ($name in $methods) {
    $expected = @($rows | Where-Object method -eq $name)
    if ($expected.Count -lt 2) { throw "Missing reference inputs for $name" }
    $canonical = $expected[0].method
    try {
        Invoke-FrameworkProcess $work $canonical "$work/novel.exe" (@($canonical) + $expected.input)
        $actual = [IO.File]::ReadAllLines("$work/$canonical.stdout")
        $lines = @('method,input,result') + @($expected | ForEach-Object { "$($_.method),$($_.input),$($_.result)" })
        if ($actual.Length -ne $lines.Count -or ($actual -join '|') -cne ($lines -join '|')) {
            throw "Mismatched results for $canonical"
        }
        Write-Host "NovaCLR $Configuration $canonical matched $($expected.Count) results"
    } catch {
        $failures += $_.Exception.Message
        Write-Warning $_.Exception.Message
    }
}
if ($failures.Count) { throw "$($failures.Count) independent method(s) failed. See $work" }
