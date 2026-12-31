#requires -Version 7.0
# Exercise only the installed compiler and private headers. Runtime selection
# and actual VM execution are separate obligations of the static host tests.
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$Cases,
    [string]$Dotnet = 'dotnet',
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$OutDir = (Join-Path ([IO.Path]::GetTempPath()) ("nova-package-" + [guid]::NewGuid()))
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$prefixPath = (Get-Item -LiteralPath $Prefix).FullName
$tool = "$prefixPath/bin/ncr_aot.exe"
$headers = "$prefixPath/share/novaclr"
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$framework = "$(Split-Path -Parent $dn)/shared/Microsoft.NETCore.App/10.0.14"
$grants = @('--framework', "$framework/System.Private.CoreLib.dll",
            "$framework/System.Runtime.dll", "$framework/System.Collections.dll")
$inputFile = (Get-Item -LiteralPath $Cases).FullName
if ((Get-FileHash -LiteralPath $inputFile).Hash -ne
    '8D3B4D87A0B0453BF96A4BE896D2E06485EB28954AEE5F1538C9AAEBD1C148D3') {
    throw 'Use KernelCases.dll from tests/kernel/reference/verify.ps1'
}
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
Write-Output "AOT package work directory $work"

function Test-PackageRejection([string[]]$Arguments) {
    & $tool rejected.cpp @Arguments
    if ($LASTEXITCODE -ne 1 -or (Test-Path rejected.cpp) -or (Test-Path rejected.cpp.tmp)) {
        throw "Expected clean rejection for $Arguments"
    }
}

Push-Location -LiteralPath $work
try {
    $entry = @('Nova.Tests.KernelCases', 'Interior', 'i32(i32)', $inputFile)
    $leaf = @('Nova.Tests.KernelCases', 'Clamp', 'i32(i32)', $inputFile)
    foreach ($mode in 'root','callees','all') {
        & $tool "$mode.cpp" 4501 managed $mode @entry @grants
        if ($LASTEXITCODE) { throw "Generation failed for $mode" }
        $source = Get-Content -LiteralPath "$mode.cpp" -Raw
        $count = [regex]::Matches($source, 'extern "C" novaclr::aot::Action ncr_mixed_\d+\(').Count
        $expected = @{root=1; callees=5; all=6}[$mode]
        if ($count -ne $expected) { throw "Unexpected $mode symbol count $count" }
    }
    Copy-Item -LiteralPath $inputFile -Destination 'renamed input.dll'
    & $tool replay.cpp 4501 managed root Nova.Tests.KernelCases Interior 'i32(i32)' 'renamed input.dll' @grants
    if ($LASTEXITCODE -or (Get-FileHash replay.cpp).Hash -ne (Get-FileHash root.cpp).Hash) {
        throw 'The same image and target must reproduce byte-identical output'
    }
    & $tool leaf.cpp 4294967295 scalar root @leaf
    if ($LASTEXITCODE) { throw 'Scalar generation failed' }
    $cpp = if ($Configuration -eq 'Debug') {
        '/MDd','/D_ITERATOR_DEBUG_LEVEL=0','/Od'
    } else {
        '/MD','/O2','/DNDEBUG'
    }
    & cl /nologo /std:c++17 /W4 /WX /utf-8 /EHsc @cpp /I $headers /c root.cpp callees.cpp all.cpp leaf.cpp
    if ($LASTEXITCODE) { throw 'Generated code did not compile with installed headers' }

    foreach ($id in '0','4294967296','1x','-1') {
        Test-PackageRejection (@($id,'scalar','root') + $leaf)
    }
    Test-PackageRejection (@('1','scalar','callees') + $leaf)
    Test-PackageRejection (@('1','scalar','root') + $leaf + $grants)
    Test-PackageRejection (@('1','managed','root') + $entry)
    Test-PackageRejection (@('1','managed','root') + $entry + @('--framework',$inputFile))
    Test-PackageRejection (@('1','scalar','root','Nova.Tests.KernelCases','Clamp','i32()',$inputFile))
    $original = (Get-FileHash root.cpp).Hash
    & $tool root.cpp 1 scalar root @leaf
    if ($LASTEXITCODE -ne 1 -or (Get-FileHash root.cpp).Hash -ne $original) {
        throw 'Existing output was not preserved'
    }
    Write-Output 'PASS installed package generator, selection, deterministic output and rejections'
} finally {
    Pop-Location
}
