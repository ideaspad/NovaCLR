#requires -Version 7.0
# O5 shallow clone and GC differential. Supply one matching source snapshot and library.
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Library,
    [Parameter(Mandatory)][string]$Framework,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release'
)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $OutDir) { throw 'Choose a fresh directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$fx = (Get-Item -LiteralPath $Framework).FullName
$root = (Get-Item -LiteralPath $Source).FullName
$lib = (Get-Item -LiteralPath $Library).FullName
$sdk = Split-Path (Split-Path (Split-Path $fx))
$dotnet = "$sdk/dotnet.exe"
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$refs = Get-ChildItem "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0/*.dll" |
    ForEach-Object { '-r:' + $_.FullName }
$flags = @('-nologo','-noconfig','-nostdlib+','-langversion:14','-optimize+','-deterministic+')
$native = @('/nologo','/std:c++17','/W4','/WX','/EHsc','/utf-8',"/I$root/src","/I$root/include")
if ($Configuration -eq 'Debug') { $native += '/MDd','/Od','/RTC1','/D_ITERATOR_DEBUG_LEVEL=0' }
else { $native += '/MD','/O2','/DNDEBUG' }
Push-Location $work
try {
    & $dotnet $csc @flags -target:library -out:Cases.dll @refs "$PSScriptRoot/Ownership.cs"
    if ($LASTEXITCODE) { throw 'Input assembly compilation failed' }
    & $dotnet $csc @flags -target:exe -out:Oracle.dll @refs -r:Cases.dll "$PSScriptRoot/Oracle.cs"
    if ($LASTEXITCODE) { throw 'Oracle compilation failed' }
    $options = @{ runtimeOptions = @{ tfm='net10.0'; rollForward='Disable'
        framework=@{ name='Microsoft.NETCore.App'; version='10.0.14' } } }
    $options | ConvertTo-Json -Depth 3 | Set-Content Oracle.runtimeconfig.json -Encoding utf8
    & $dotnet Oracle.dll > samples.txt
    if ($LASTEXITCODE) { throw 'Reference execution failed' }
    & cl.exe @native "$PSScriptRoot/lifetime_test.cpp" $lib bcrypt.lib /Fe:ownership.exe
    if ($LASTEXITCODE) { throw 'VM fixture build failed' }
    Get-FileHash -LiteralPath $lib,'Cases.dll','Oracle.dll','ownership.exe','samples.txt',
        "$fx/System.Private.CoreLib.dll","$fx/System.Runtime.dll","$fx/System.Collections.dll",
        "$fx/System.Threading.dll" |
        Export-Csv hashes.csv
    & ./ownership.exe Cases.dll $fx samples.txt | Tee-Object -FilePath observed.txt
    if ($LASTEXITCODE) { throw 'Managed clone service or move path mismatch' }
} finally {
    Pop-Location
}

