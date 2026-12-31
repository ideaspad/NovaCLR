#requires -Version 7.0
# The private C++ drivers and the installed archive must be from the same build.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][ValidateSet('Debug', 'Release')][string]$Configuration,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $dn -Parent
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$framework = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$core = "$framework/System.Private.CoreLib.dll"
$runtime = "$framework/System.Runtime.dll"
$lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
$src = (Get-Item -LiteralPath "$PSScriptRoot/../../src").FullName
$tests = $PSScriptRoot
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new evidence directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$crt = if ($Configuration -eq 'Debug') { @('/MDd','/D_ITERATOR_DEBUG_LEVEL=0','/Od','/RTC1') } else { @('/MD','/O2','/DNDEBUG') }

function New-R5Fixture([string]$Source, [string[]]$References = @()) {
    $name = Split-Path $Source -Leaf
    $flags = @("-r:$ref/System.Runtime.dll")
    foreach ($item in $References) { $flags += "-r:$ref/$item.dll" }
    & $dn $csc -nologo -noconfig -nostdlib+ -langversion:14 -deterministic+ -optimize+ -warnaserror+ -target:library @flags "-out:$name.dll" "$tests/$Source.cs"
    if ($LASTEXITCODE) { throw "Compiling $name failed" }
}

function Test-R5Driver([string]$Source, [string[]]$Inputs) {
    $name = Split-Path $Source -Leaf
    & cl.exe /nologo /EHsc /std:c++17 /utf-8 /W4 /WX @crt "/I$src" /sourceDependencies "$name.json" "$tests/${Source}_test.cpp" "/Fe$name.exe" /link $lib bcrypt.lib 2>&1 |
        Tee-Object -FilePath "$name.build.log" | Out-Host
    if ($LASTEXITCODE) { throw "Building $name failed" }
    & "./$name.exe" @Inputs 2>&1 | Tee-Object -FilePath "$name.log" | Out-Host
    if ($LASTEXITCODE) { throw "Running $name failed" }
}

Push-Location -LiteralPath $work
try {
    & "$tests/bcl/configuration_reference.ps1" -Dotnet $dn -OutDir "$work/configuration" |
        Tee-Object -FilePath 'configuration.reference.log' | Out-Host
    & "$tests/metadata/resource_reference.ps1" -Dotnet $dn -OutDir "$work/resources" |
        Tee-Object -FilePath 'resource.reference.log' | Out-Host
    New-R5Fixture 'bcl/ArrayQueryCases'
    New-R5Fixture 'bcl/ExplicitInitialization'
    New-R5Fixture 'types/StaticCases'
    New-R5Fixture 'types/Reflect'
    New-R5Fixture 'vm/VolatileFields'
    New-R5Fixture 'boxing/Places' @('System.Collections')
    # R5 grants CoreLib itself. The System.Threading facade is a separate input
    # and must not be inferred from the presence of a host SDK.
    & $dn $csc -nologo -noconfig -nostdlib+ -langversion:14 -deterministic+ -optimize+ -warnaserror+ -target:library "-r:$core" -out:MonitorCore.dll "$tests/bcl/MonitorCases.cs"
    if ($LASTEXITCODE) { throw 'Compiling MonitorCore failed' }
    New-R5Fixture 'vm/transfer/Transfer' @('System.Collections')
    Test-R5Driver 'metadata/manifest_resource' @($core, 'resources/ResourceReference.dll', 'resources/core-resource.bin')
    Test-R5Driver 'bcl/resource_access' @($core, 'resources/ResourceReference.dll', 'resources/core-resource.bin')
    Test-R5Driver 'bcl/configuration_facts' @('configuration/ConfigurationCases.dll', $framework)
    Test-R5Driver 'bcl/array_type_query' @('ArrayQueryCases.dll', $core, $runtime)
    Test-R5Driver 'bcl/class_constructor' @($core, $runtime, 'ExplicitInitialization.dll')
    Test-R5Driver 'types/static_dispatch' @($core, $runtime, 'StaticCases.dll')
    Test-R5Driver 'types/runtime_type' @($core, $runtime, 'Reflect.dll')
    Test-R5Driver 'vm/volatile_fields' @('VolatileFields.dll', $framework)
    Test-R5Driver 'vm/static_borrow' @('Places.dll', $framework)
    Test-R5Driver 'bcl/monitor_il' @('MonitorCore.dll', $framework)
    Test-R5Driver 'bcl/copy_path' @('Transfer.dll', $framework)
    $files = @(Get-ChildItem -LiteralPath $work -Recurse -File -Filter '*.dll' | ForEach-Object FullName)
    Get-FileHash -LiteralPath ($files + @($lib,$core,$runtime,$csc,"$framework/System.Collections.dll")) |
        Select-Object Hash,Path | Export-Csv -LiteralPath inputs.csv -NoTypeInformation
    Write-Output "R5 fixture drivers passed in $Configuration"
} finally {
    Pop-Location
}
