#requires -Version 7.0
# Windows x64, MSVC. Exercise each matching Debug or Release installation.
# LegacyPrefix, when present, is a matching R6 SDK, not a rebuilt R7 prefix.
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$Cases,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$LegacyPrefix,
    [string]$Dotnet = 'dotnet'
)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -Path $OutDir -ItemType Directory).FullName
$dotnetPath = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$framework = Join-Path (Split-Path -Parent $dotnetPath) 'shared/Microsoft.NETCore.App/10.0.14'
foreach ($name in 'System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll') {
    Copy-Item -LiteralPath "$framework/$name" -Destination $work
}
Copy-Item -LiteralPath $Cases -Destination "$work/KernelCases.dll"
if ((Get-FileHash "$work/KernelCases.dll").Hash -ne
    '8D3B4D87A0B0453BF96A4BE896D2E06485EB28954AEE5F1538C9AAEBD1C148D3') {
    throw 'Expected original KernelCases.dll from tests/kernel/reference/verify.ps1'
}

function Copy-ConsumerSdk([string]$Source, [string]$Name) {
    $destination = "$work/$Name"
    New-Item -Path "$destination/include/novaclr" -ItemType Directory | Out-Null
    Copy-Item -LiteralPath "$Source/include/novaclr/api.h" -Destination "$destination/include/novaclr"
    Copy-Item -LiteralPath "$Source/lib/novaclr.lib" -Destination $destination
}

function Test-Consumer([string]$Name, [string]$Obj, [string]$Sdk, [string]$Mode) {
    & link.exe /nologo "/out:$Name.exe" $Obj "$Sdk/novaclr.lib" bcrypt.lib
    if ($LASTEXITCODE) { throw "Failed to link $Name" }
    & "./$Name.exe" $Mode | Tee-Object -FilePath "$Name.log" | Out-Host
    if ($LASTEXITCODE) { throw "Failed to run $Name" }
}

Copy-ConsumerSdk $Prefix 'current'
Copy-Item -LiteralPath "$PSScriptRoot/drain.c","$PSScriptRoot/Fault.cs" -Destination $work
if ($LegacyPrefix) {
    Copy-ConsumerSdk $LegacyPrefix 'legacy'
    Copy-Item -LiteralPath "$PSScriptRoot/legacy.c" -Destination $work
}
$flags = @('/nologo','/std:c11','/TC','/c','/W4','/WX','/utf-8')
if ($Configuration -eq 'Debug') { $flags += '/Od','/MDd' } else { $flags += '/O2','/MD','/DNDEBUG' }
Write-Host "R7 consumer $Configuration evidence $work"
Push-Location -LiteralPath $work
try {
    $sdk = Split-Path -Parent $dotnetPath
    $ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0/System.Runtime.dll"
    & $dotnetPath "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll" -nologo -noconfig '-nostdlib+' '-langversion:14' `
        '-optimize+' '-deterministic+' '-warnaserror+' '-target:library' "-r:$ref" '-out:Fault.dll' Fault.cs
    if ($LASTEXITCODE) { throw 'Failed to compile the budget fixture' }
    Get-FileHash -Path './*.dll','./*/include/novaclr/api.h','./*/novaclr.lib','./*.c' |
        Select-Object Hash, Path | Export-Csv -LiteralPath 'inputs.csv'
    & cl.exe @flags /Icurrent/include drain.c
    if ($LASTEXITCODE) { throw 'Failed to compile R7 consumer' }
    Test-Consumer 'drain' 'drain.obj' 'current' 'current'
    if ($LegacyPrefix) {
        & cl.exe @flags /Ilegacy/include legacy.c
        if ($LASTEXITCODE) { throw 'Failed to compile R6 consumer' }
        Test-Consumer 'legacy-control' 'legacy.obj' 'legacy' 'legacy'
        Test-Consumer 'legacy-on-current' 'legacy.obj' 'current' 'current'
        Test-Consumer 'current-on-legacy' 'drain.obj' 'legacy' 'legacy'
    } else {
        Write-Host 'No R6 prefix supplied. Only R7 header and library were exercised.'
    }
} finally {
    Pop-Location
}
