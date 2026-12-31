# Extra dispatch, identity and closed-value probes require private headers from
# the same revision as the installed library. External C11 tests are separate.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$SourceRoot,
    [Parameter(Mandatory)][ValidateSet('Debug', 'Release')][string]$Configuration,
    [Parameter(Mandatory)][string]$Cases,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $dn -Parent
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0/System.Runtime.dll'
$fx = Join-Path $sdk 'shared/Microsoft.NETCore.App/10.0.14'
$core = Join-Path $fx 'System.Private.CoreLib.dll'
$runtime = Join-Path $fx 'System.Runtime.dll'
$collections = Join-Path $fx 'System.Collections.dll'
$lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
$include = (Get-Item -LiteralPath "$Prefix/include").FullName
$src = (Get-Item -LiteralPath "$SourceRoot/src").FullName
$tests = Split-Path $PSScriptRoot -Parent
$casesFile = (Get-Item -LiteralPath $Cases).FullName
foreach ($inputFile in $csc,$ref,$core,$runtime,$collections) {
    if (!(Test-Path -LiteralPath $inputFile -PathType Leaf)) { throw "Missing $inputFile" }
}
if (Test-Path -LiteralPath $OutDir) { throw 'Output directory must be new' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$crt = if ($Configuration -eq 'Debug') { @('/MDd','/D_ITERATOR_DEBUG_LEVEL=0','/Od','/RTC1') } else { @('/MD','/O2','/DNDEBUG') }

function New-ManagedFixture([string]$Name, [string]$Path) {
    & $dn $csc /nologo /noconfig /nostdlib+ /langversion:14 /deterministic+ /optimize+ /warnaserror+ /target:library "/r:$ref" "/out:$Name.dll" "$tests/$Path.cs"
    if ($LASTEXITCODE) { throw "Compiling $Name failed" }
}

function Test-PrivateDriver([string]$Path, [string[]]$Parameters) {
    $name = Split-Path $Path -Leaf
    & cl.exe /nologo /EHsc /std:c++17 /utf-8 /W4 /WX @crt "/I$src" "/I$include" /sourceDependencies "$name.json" "$tests/${Path}_test.cpp" "/Fe$name.exe" /link $lib bcrypt.lib 2>&1 |
        Tee-Object -FilePath "$name.build.log" | Out-Host
    if ($LASTEXITCODE) { throw "Building $name failed" }
    & "./$name.exe" @Parameters 2>&1 | Tee-Object -FilePath "$name.log" | Out-Host
    if ($LASTEXITCODE) { throw "Running $name failed" }
}

Push-Location -LiteralPath $work
try {
    & "$PSScriptRoot/dispatch_inputs.ps1" -Dotnet $dn -OutDir "$work/dispatch-input" |
        Tee-Object -FilePath 'microsoft.log' | Out-Host
    $inputDir = Join-Path $work 'dispatch-input'
    Test-PrivateDriver 'types/dispatch_plan' @("$inputDir/DispatchEntry.dll", $core, "$inputDir/Consumer.dll",
                                              "$inputDir/original/Interfaces.dll", "$inputDir/Interfaces.dll")
    New-ManagedFixture 'DispatchCases' 'types/DispatchCases'
    New-ManagedFixture 'Relations' 'types/relations_fixture'
    New-ManagedFixture 'ProofCases' 'ir/ProofCases'
    New-ManagedFixture 'TypeCases' 'bcl/TypeCases'
    New-ManagedFixture 'StringCases' 'bcl/StringCases'
    New-ManagedFixture 'EmptyCases' 'bcl/EmptyCases'
    Test-PrivateDriver 'types/dispatch' @('DispatchCases.dll')
    Test-PrivateDriver 'types/assignability' @($casesFile, $core, $runtime, $collections, 'Relations.dll')
    Test-PrivateDriver 'ir/proof' @('ProofCases.dll', $fx)
    Test-PrivateDriver 'bcl/type_queries' @('TypeCases.dll', $core, $runtime)
    Test-PrivateDriver 'bcl/string_fields' @($core, $runtime, 'StringCases.dll')
    Test-PrivateDriver 'bcl/core_activation' @($core, $runtime, 'EmptyCases.dll')
    $files = @(Get-ChildItem -LiteralPath $work -Recurse -File -Filter '*.dll' | ForEach-Object FullName)
    Get-FileHash -LiteralPath ($files + @($lib,$core,$runtime,$collections,$casesFile,$csc,$ref)) |
        Select-Object Hash,Path | Export-Csv -LiteralPath inputs.csv -NoTypeInformation
    Write-Output "Closed dispatch and type checks passed in $Configuration"
} finally {
    Pop-Location
}
