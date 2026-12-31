#requires -Version 7.0
# Run from an x64 MSVC shell. BuildDir is the single-configuration Ninja
# tree built with NOVACLR_BUILD_AOT_TOOL=ON from the same source revision.
param(
    [Parameter(Mandatory)][string]$BuildDir,
    [Parameter(Mandatory)][string]$Cases,
    [Parameter(Mandatory)][string]$Framework,
    [ValidateSet('Debug', 'Release')][string]$Config = 'Debug',
    [string]$SourceDir = "$PSScriptRoot/../../..",
    [string]$OutDir = (Join-Path ([IO.Path]::GetTempPath()) ("nova-gc-aot-" + [guid]::NewGuid()))
)
$ErrorActionPreference = 'Stop'
$source = (Get-Item -LiteralPath $SourceDir).FullName
$builder = (Get-Item -LiteralPath "$BuildDir/ncr_aot.exe").FullName
$library = (Get-Item -LiteralPath "$BuildDir/novaclr.lib").FullName
$image = (Get-Item -LiteralPath $Cases).FullName
$runtime = (Get-Item -LiteralPath $Framework).FullName
$test = (Get-Item -LiteralPath "$PSScriptRoot/cooperative_managed_test.cpp").FullName
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$flags = @('/nologo','/std:c++17','/W4','/WX','/EHsc','/utf-8','/I',"$source/src")
if ($Config -eq 'Debug') { $flags += '/MDd','/D_ITERATOR_DEBUG_LEVEL=0','/Od','/RTC1' }
else { $flags += '/MD','/O2','/DNDEBUG' }
$inputs = @('Nova.Tests.KernelCases','Interior','i32(i32)',$image,'--framework',
            "$runtime/System.Private.CoreLib.dll", "$runtime/System.Runtime.dll",
            "$runtime/System.Collections.dll")
Write-Output "Cooperative AOT evidence $work"
Push-Location -LiteralPath $work
try {
    & cl.exe @flags /c $test /Fo:main.obj
    if ($LASTEXITCODE) { throw 'Test compilation failed' }
    foreach ($selection in 'root','callees','all') {
        & $builder "$selection.cpp" 7011 managed $selection @inputs
        if ($LASTEXITCODE) { throw "Package generation failed for $selection" }
        & cl.exe @flags main.obj "$selection.cpp" $library bcrypt.lib "/Fe:$selection.exe"
        if ($LASTEXITCODE) { throw "Generated package link failed for $selection" }
        & "./$selection.exe" $image $runtime $selection | Tee-Object -FilePath "$selection.log"
        if ($LASTEXITCODE) { throw "Cooperative execution failed for $selection" }
    }
} finally {
    Pop-Location
}
