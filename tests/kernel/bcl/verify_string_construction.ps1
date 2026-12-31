# Requires x64 MSVC and the internal static library of the matching build.
param(
    [Parameter(Mandatory)][string]$OutDir,
    [Parameter(Mandatory)][string]$Library,
    [ValidateSet('Debug', 'Release')][string]$Config = 'Release',
    [string]$Dotnet = 'dotnet'
)
$ErrorActionPreference = 'Stop'
$exe = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $exe
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$framework = Join-Path $sdk 'shared/Microsoft.NETCore.App/10.0.14'
$root = (Resolve-Path "$PSScriptRoot/../../..").Path
$lib = (Resolve-Path -LiteralPath $Library).Path
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$dest = (New-Item -ItemType Directory -Path $OutDir).FullName
$cases = Join-Path $dest 'StringConstructionCases.dll'
& $exe $csc -nologo -noconfig -nostdlib+ -optimize+ -target:library -langversion:14 -deterministic+ `
    -warnaserror+ "-r:$ref/System.Runtime.dll" "-r:$ref/System.Memory.dll" "-out:$cases" "$PSScriptRoot/StringConstructionCases.cs"
if ($LASTEXITCODE) { throw 'StringConstructionCases compilation failed' }
$flags = @('/nologo', '/utf-8', '/std:c++17', '/EHsc', '/W4', '/WX', "/I$root/src", "/I$root/include")
if ($Config -eq 'Debug') { $flags += @('/MDd', '/Od', '/D_ITERATOR_DEBUG_LEVEL=0') }
else { $flags += @('/MD', '/O2', '/DNDEBUG') }
Push-Location $dest
try {
    & cl.exe @flags "$PSScriptRoot/string_construction_test.cpp" $lib bcrypt.lib /Fe:string_construction.exe
    if ($LASTEXITCODE) { throw 'String construction test build failed' }
    & ./string_construction.exe $cases $framework
    if ($LASTEXITCODE) { throw 'String construction test failed' }
} finally {
    Pop-Location
}
