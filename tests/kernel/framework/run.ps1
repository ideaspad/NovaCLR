#requires -Version 7.0
# In an x64 MSVC developer shell, use the unchanged original/ fixture from
# tests/kernel/reference/verify.ps1 (KernelCases.dll and Reference.dll).
# ./tests/kernel/framework/run.ps1 -Prefix $installed -Dotnet $dn -Cases $cases -Stage R3 -OutDir $fresh
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$Cases,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('R3','R4','R5')][string]$Stage = 'R3',
    [ValidateSet('Debug','Release')][string]$Configuration = 'Debug',
    [string]$Dotnet = 'dotnet',
    [string]$Compiler = 'cl.exe'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/process.ps1"
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$cl = (Get-Command $Compiler -CommandType Application | Select-Object -First 1).Source
$fx = Join-Path (Split-Path -Parent $dn) 'shared/Microsoft.NETCore.App/10.0.14'
$ref = Join-Path (Split-Path -Parent $dn) 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$header = (Get-Item -LiteralPath "$Prefix/include/novaclr/api.h").FullName
$include = Split-Path -Parent (Split-Path -Parent $header)
$lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
$fixture = (Get-Item -LiteralPath $Cases).DirectoryName
if (Test-Path -LiteralPath $OutDir) { throw 'A new output directory is required' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$reference = (New-Item -ItemType Directory -Path "$work/reference").FullName
$Stage = $Stage.ToUpperInvariant()

function Copy-FrameworkFixture([string]$Source, [string]$Destination, [string]$Digest) {
    Copy-Item -LiteralPath $Source -Destination $Destination
    if ((Get-FileHash -LiteralPath $Destination -Algorithm SHA256).Hash -ne $Digest) {
        throw "Unexpected input bytes for $Destination"
    }
}

# The Microsoft process receives the original business assembly only. The
# client reads separate copies and never launches a managed runtime.
Copy-FrameworkFixture $Cases "$reference/KernelCases.dll" '8D3B4D87A0B0453BF96A4BE896D2E06485EB28954AEE5F1538C9AAEBD1C148D3'
Copy-FrameworkFixture "$fixture/Reference.dll" "$reference/Reference.dll" '234B551D0CE7989FE0FAA1BD5F6F8BFD08FB0DD420A480E43EB0E2032E0BE201'
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$reference/Reference.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
Invoke-FrameworkProcess -Work $reference -Name 'microsoft' -Executable $dn -Arguments @('Reference.dll')
$oracle = @(Get-Content -LiteralPath "$reference/microsoft.stdout")
if ($oracle.Count -ne 12 -or $oracle[0] -cne 'sequence,method,input,result') {
    throw 'Unexpected Microsoft transcript'
}
$rows = switch ($Stage) {
    'R3' { 0,7 }
    'R4' { 0,7,10,11 }
    'R5' { 0..11 }
}
$expected = $oracle[$rows]
$expected | Set-Content -LiteralPath "$work/expected.csv" -Encoding utf8NoBOM
Copy-Item -LiteralPath "$reference/KernelCases.dll" -Destination $work
Copy-FrameworkFixture "$fx/System.Private.CoreLib.dll" "$work/System.Private.CoreLib.dll" '69D56E12535D3A8F2F8F89AC8F97577E6DC788D26F2E7B69BE8FB5F6FF17FF28'
Copy-FrameworkFixture "$fx/System.Runtime.dll" "$work/System.Runtime.dll" 'D6B4189C8E9AFCE3629B27C902C198A54AD3A355EC8409D3880B3B68FB1CF445'
Copy-FrameworkFixture "$fx/System.Collections.dll" "$work/System.Collections.dll" '78D429A901A73A09CDA6037BEFAA56B79BFA557000B2A69BA1C1210253C0B21D'
Copy-FrameworkFixture "$ref/System.Runtime.dll" "$work/ReferenceRuntime.dll" '83718200954ACB9052D8FF716053BCA0FB8F591CACD59D5FE821AE8A19565382'

Copy-Item -LiteralPath "$PSScriptRoot/framework.c" -Destination $work
$mode = if ($Configuration -eq 'Debug') { @('/MDd','/Od') } else { @('/MD','/O2') }
$options = @('/nologo','/TC','/std:c11','/W4','/WX','/utf-8') + $mode +
    @('/sourceDependencies','consumer-deps.json','/I',$include,'framework.c','/Fe:framework.exe','/link',$lib,'bcrypt.lib')
Invoke-FrameworkProcess -Work $work -Name 'consumer-build' -Executable $cl -Arguments $options
$headers = (Get-Content -LiteralPath "$work/consumer-deps.json" -Raw | ConvertFrom-Json).Data.Includes
if ($headers -notcontains $header) { throw 'Compiler did not consume the installed header' }
$files = @(Get-ChildItem -LiteralPath $work -File | Where-Object Extension -in '.dll','.c','.exe')
Get-FileHash -Algorithm SHA256 -LiteralPath ($files.FullName + @($header, $lib, $cl, $PSCommandPath,
    "$PSScriptRoot/process.ps1", "$reference/Reference.dll", "$reference/Reference.runtimeconfig.json")) |
    Select-Object Hash, @{Name='File'; Expression={[IO.Path]::GetFileName($_.Path)}} | Export-Csv -LiteralPath "$work/hashes.csv"

foreach ($order in 'forward','reverse') {
    Invoke-FrameworkProcess -Work $work -Name $order -Executable "$work/framework.exe" -Arguments @($Stage,$order,'ReferenceRuntime.dll')
    $actual = @(Get-Content -LiteralPath "$work/$order.stdout")
    if (($actual -join "`n") -cne ($expected -join "`n")) {
        throw "Compare $work/$order.stdout and $work/expected.csv"
    }
    Write-Host "NovaCLR $Stage $Configuration $order OK, $($expected.Count - 1) results match .NET 10.0.14"
}
