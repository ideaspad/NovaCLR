#requires -Version 7.2
# Application-level C# tests only, using SDK 10.0.403 and runtime 10.0.14.
# ./run.ps1 -Dotnet dotnet -OutDir (Join-Path $env:TEMP ([guid]::NewGuid()))
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release'
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $dn
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$core = "$sdk/shared/Microsoft.NETCore.App/10.0.14/System.Private.CoreLib.dll"
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$oracle = (New-Item -ItemType Directory -Path "$work/reference").FullName
$opts = '-nologo','-noconfig','-nostdlib+','-langversion:14','-deterministic+','-warnaserror+'
$opts += if ($Configuration -eq 'Debug') { '-optimize-' } else { '-optimize+' }
Push-Location $oracle
try {
    & $dn $csc @opts -target:library "-r:$ref/System.Runtime.dll" -out:Cases.dll "$PSScriptRoot/Cases.cs"
    if ($LASTEXITCODE) { throw 'Fixture compilation failed' }
    & $dn $csc @opts -target:library "-r:$ref/System.Runtime.dll" -out:Cross.dll "$PSScriptRoot/Cross.cs"
    if ($LASTEXITCODE) { throw 'Cross-entry fixture compilation failed' }
    $refs = Get-ChildItem "$ref/*.dll" | ForEach-Object { '-r:' + $_.FullName }
    & $dn $csc @opts -target:exe @refs -r:Cases.dll -r:Cross.dll -out:Reference.dll "$PSScriptRoot/Reference.cs"
    if ($LASTEXITCODE) { throw 'Test compilation failed' }
    '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"},"rollForward":"Disable"}}' |
        Set-Content -Encoding ascii Reference.runtimeconfig.json
    & $dn ./Reference.dll 2>&1 | Tee-Object reference.log
    if ($LASTEXITCODE) { throw 'Microsoft delegate test failed' }
    $expected = @(Get-Content expected.tsv)
    if ($expected.Count -ne 39 -or @(Get-Content cross.tsv).Count -ne 10) {
        throw 'Incomplete Microsoft transcript'
    }
    $artifacts = @((Get-ChildItem -File).FullName) + @($PSCommandPath, "$PSScriptRoot/Cases.cs",
        "$PSScriptRoot/Cross.cs", "$PSScriptRoot/Reference.cs", $dn, $csc, $core, "$ref/System.Runtime.dll")
    Get-FileHash -LiteralPath $artifacts | Select-Object Hash,Path | Export-Csv hashes.csv
    Write-Host "Microsoft reference $Configuration in $oracle"
} finally { Pop-Location }
