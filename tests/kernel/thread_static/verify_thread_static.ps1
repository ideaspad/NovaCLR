# PowerShell 7, x64 MSVC. The observer is separate from the NovaCLR process.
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
$fixture = Join-Path $work 'ThreadStorage.dll'
$source = Join-Path $PSScriptRoot 'ThreadStorage.cs'
$test = Join-Path $PSScriptRoot 'thread_static_test.cpp'
& $exe $csc -nologo -noconfig -nostdlib+ -target:library -unsafe -optimize+ -warnaserror+ -langversion:14 `
    -deterministic+ @refs "-out:$fixture" $source
if ($LASTEXITCODE) { throw "Compilation of thread storage fixture failed ($LASTEXITCODE)" }

$observer = Join-Path $work 'ThreadReference.dll'
$observerSource = Join-Path $PSScriptRoot 'ThreadReference.cs'
& $exe $csc -nologo -noconfig -nostdlib+ -target:exe -optimize+ -warnaserror+ -langversion:14 `
    -deterministic+ @refs "-out:$observer" "-r:$fixture" $observerSource
if ($LASTEXITCODE) { throw "Compilation of Microsoft observer failed ($LASTEXITCODE)" }
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$work/ThreadReference.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
$expected = @(& $exe $observer)
if ($LASTEXITCODE -or $expected.Count -ne 17) { throw 'Microsoft thread static observer failed' }
$expected | Set-Content -LiteralPath "$work/reference.log" -Encoding utf8NoBOM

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
    foreach ($file in "$public/novaclr/api.h", "$private/runtime/call_driver.h", "$private/vm/thread_identity.h") {
        if ($deps.Data.Includes -notcontains (Get-Item -LiteralPath $file).FullName) {
            throw "Header mismatch $file"
        }
    }
    $native = Join-Path $work 'thread_static_test.exe'
    $inputs = @($library, $fixture, $compiler, $csc, $test, $source, $native, $observer, $observerSource,
                "$runtime/System.Private.CoreLib.dll", "$runtime/System.Runtime.dll") + $deps.Data.Includes
    Get-FileHash -Algorithm SHA256 -LiteralPath $inputs |
        Select-Object Hash, Path | Export-Csv -LiteralPath inputs.csv
    & $native $fixture $runtime 2>&1 | Tee-Object -FilePath test.log | Out-Host
    if ($LASTEXITCODE) { throw "Thread static verification failed ($LASTEXITCODE)" }
    $actual = @(Get-Content -LiteralPath test.log)
    if ($actual.Count -ne $expected.Count) { throw 'Unexpected result count' }
    for ($i = 0; $i -lt $actual.Count; ++$i) {
        if ($actual[$i] -cne $expected[$i]) { throw "Thread static result mismatch at $i" }
    }
} finally {
    Pop-Location
}
Write-Output "Thread static comparison $Configuration passed in $work"
