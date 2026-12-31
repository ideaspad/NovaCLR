#requires -Version 7.2
# In an x64 MSVC developer shell supply the exact source tree that produced
# the library. This test uses private headers alongside the public ABI.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$Cases,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$SourceTree = "$PSScriptRoot/../../..",
    [string]$Dotnet = 'dotnet',
    [ValidateSet('Debug','Release')][string]$Configuration = 'Debug'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$install = (Get-Item -LiteralPath $Prefix).FullName
$source = (Get-Item -LiteralPath "$SourceTree/src").FullName
$fixture = (Get-Item -LiteralPath $Cases).FullName
if ((Get-FileHash -LiteralPath $fixture).Hash -ne '8D3B4D87A0B0453BF96A4BE896D2E06485EB28954AEE5F1538C9AAEBD1C148D3') {
    throw 'Use the original KernelCases.dll'
}
$hostPath = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $hostPath
$framework = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0/System.Memory.dll"
$library = "$install/lib/novaclr.lib"
& "$PSScriptRoot/manifest.ps1" -Framework $framework -Source "$source/loader/framework_input.cpp" `
    -ReferenceOut "$work/reference" -Dotnet $hostPath
$flags = if ($Configuration -eq 'Debug') { '/MDd','/D_ITERATOR_DEBUG_LEVEL=0','/Od','/RTC1' } else { '/MD','/O2','/DNDEBUG' }
Push-Location $work
try {
    & cl.exe /nologo /std:c++17 /EHsc /utf-8 /W4 /WX @flags "/I$source" "/I$install/include" `
        "$PSScriptRoot/manifest_test.cpp" $library bcrypt.lib 2>&1 | Tee-Object compile.log
    if ($LASTEXITCODE) { throw 'Manifest test compilation failed' }
    & ./manifest_test.exe $framework "$work/reference/files.txt" $fixture $ref 2>&1 | Tee-Object manifest.log
    if ($LASTEXITCODE) { throw 'Manifest validation failed' }
    Get-FileHash -LiteralPath @("$source/loader/framework_input.cpp", "$source/loader/framework_input.h",
        "$source/types/binding.cpp", "$source/runtime/catalog.cpp", "$install/include/novaclr/api.h",
        "$PSScriptRoot/FrameworkReference.cs", "$PSScriptRoot/manifest_test.cpp", "$PSScriptRoot/manifest.ps1",
        $PSCommandPath, $library, $fixture, $ref, "$work/reference/observed.tsv", "$work/manifest_test.exe") |
        Select-Object Hash, Path | Export-Csv -LiteralPath hashes.csv
} finally {
    Pop-Location
}
