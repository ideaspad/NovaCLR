# PowerShell 7, x64 MSVC. Compile a library with no entry point or runtimeconfig.
# The fixture must never run on Microsoft .NET. Only the native test consumes it.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$SourceRoot,
    [Parameter(Mandatory)][ValidateSet('Debug', 'Release')][string]$Configuration,
    [Parameter(Mandatory)][string]$Dotnet,
    [Parameter(Mandatory)][string]$OutDir
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$library = (Get-Item -LiteralPath (Join-Path $Prefix 'lib/novaclr.lib')).FullName
$public = (Get-Item -LiteralPath (Join-Path $Prefix 'include')).FullName
$private = (Get-Item -LiteralPath (Join-Path $SourceRoot 'src')).FullName
$compiler = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
$exe = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $exe
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$runtime = Join-Path $sdk 'shared/Microsoft.NETCore.App/10.0.14'
$refs = Get-ChildItem -LiteralPath $ref -Filter '*.dll' | Sort-Object Name | ForEach-Object { '-r:' + $_.FullName }
if (Test-Path -LiteralPath $OutDir) { throw 'Output directory must be new' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$fixture = Join-Path $work 'Termination.dll'
$source = Join-Path $PSScriptRoot 'Termination.cs'
$test = Join-Path $PSScriptRoot 'termination_test.cpp'
& $exe $csc -nologo -noconfig -nostdlib+ -target:library -optimize+ -warnaserror+ -langversion:14 `
    -deterministic+ @refs "-out:$fixture" $source
if ($LASTEXITCODE) { throw "Compilation of non-executable fixture failed ($LASTEXITCODE)" }

$flags = @('/nologo', '/std:c++17', '/W4', '/WX', '/EHsc', '/utf-8', "/I$public", "/I$private")
if ($Configuration -eq 'Debug') {
    $flags += '/MDd','/D_ITERATOR_DEBUG_LEVEL=0', '/Od', '/Z7', '/RTC1'
} else {
    $flags += '/MD', '/O2', '/DNDEBUG'
}

Push-Location -LiteralPath $work
try {
    & $compiler @flags /sourceDependencies test.includes.json $test $library bcrypt.lib |
        Tee-Object -FilePath build.log | Out-Host
    if ($LASTEXITCODE) { throw "Native test compilation failed ($LASTEXITCODE)" }
    $deps = Get-Content -Raw -LiteralPath test.includes.json | ConvertFrom-Json
    foreach ($file in "$public/novaclr/api.h", "$private/runtime/call_driver.h", "$private/bcl/net10/service_catalog.h") {
        if ($deps.Data.Includes -notcontains (Get-Item -LiteralPath $file).FullName) {
            throw "Header mismatch $file"
        }
    }
    $native = Join-Path $work 'termination_test.exe'
    $inputs = @($library, $fixture, $compiler, $csc, $test, $source, $native,
                "$runtime/System.Private.CoreLib.dll", "$runtime/System.Runtime.dll") + $deps.Data.Includes
    Get-FileHash -Algorithm SHA256 -LiteralPath $inputs |
        Select-Object Hash, Path | Export-Csv -LiteralPath inputs.csv
    & $native $fixture $runtime 2>&1 | Tee-Object -FilePath test.log | Out-Host
    if ($LASTEXITCODE) { throw "Native termination refusal failed ($LASTEXITCODE)" }
    if (@(Get-Content -LiteralPath test.log).Count -ne 2) { throw 'Expected both host and driver observations' }
} finally {
    Pop-Location
}
Write-Output "Termination refusal $Configuration passed in $work"
