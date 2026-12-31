#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Candidate,
    [Parameter(Mandatory)][string]$Runtime,
    [Parameter(Mandatory)][string]$Out,
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release'
)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $Out) { throw 'Use a new evidence directory.' }
$Source = (Get-Item -LiteralPath $Source).FullName
$Candidate = (Get-Item -LiteralPath $Candidate).FullName
$Runtime = (Get-Item -LiteralPath $Runtime).FullName
$root = (Get-Item -LiteralPath "$Runtime/../../..").FullName
$dotnet = "$root/dotnet.exe"
$csc = "$root/sdk/10.0.403/Roslyn/bincore/csc.dll"
$reference = "$root/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0/System.Runtime.dll"
$work = (New-Item -ItemType Directory -Path $Out).FullName
$flags = if ($Configuration -eq 'Release') { '/MD','/O2','/DNDEBUG' } else { '/MDd','/Od','/RTC1' }
if ($Configuration -eq 'Debug' -and (Test-Path "$Source/src/runtime/cooperative_driver.cpp")) {
    $flags += '/D_ITERATOR_DEBUG_LEVEL=0'
}
Push-Location $work
try {
    & $dotnet $csc -nologo -noconfig -nostdlib+ -langversion:14 -unsafe+ -optimize+ -target:exe "-r:$reference" -out:FrameWindows.dll "$PSScriptRoot/FrameWindows.cs"
    if ($LASTEXITCODE) { throw 'Fixture build failed.' }
    '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}' |
        Set-Content FrameWindows.runtimeconfig.json -Encoding utf8NoBOM
    & $dotnet FrameWindows.dll
    if ($LASTEXITCODE) { throw 'Reference assertions failed.' }
    & cl /nologo /std:c++17 /EHsc /utf-8 /W4 /WX /permissive- @flags /I "$Source/src" "$PSScriptRoot/frame_windows.cpp" $Candidate bcrypt.lib /Fe:windows.exe
    if ($LASTEXITCODE) { throw 'Native harness build failed.' }
    & ./windows.exe FrameWindows.dll $Runtime 2>&1 | Tee-Object run.log
    if ($LASTEXITCODE) { throw 'Frame window assertions failed.' }
    Get-FileHash $Candidate, FrameWindows.dll, windows.exe, run.log | Export-Csv files.csv
} finally {
    Pop-Location
}
