#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$Dotnet = 'dotnet',
    [string]$SourceRoot = "$PSScriptRoot/../../.."
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$runtime = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$refs = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$source = (Resolve-Path $SourceRoot).Path
$prefixPath = (Resolve-Path $Prefix).Path
$flags = if ($Configuration -eq 'Debug') { '/MDd','/Od','/D_ITERATOR_DEBUG_LEVEL=0' } else { '/MD','/O2','/DNDEBUG' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
Push-Location $work
try {
    $common = @("$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll", '-nologo', '-noconfig', '-nostdlib+',
        '-langversion:14', '-warnaserror+', '-deterministic+', '-optimize+', "-r:$refs/System.Runtime.dll",
        "-r:$refs/System.Runtime.InteropServices.dll")
    foreach ($name in 'Left','Right','InteropA','InteropB','PIA','Imported') {
        $opt = switch ($name) {
            'PIA' { 'PRIMARY' }
            'Imported' { 'IMPORTED' }
            { $_ -in 'InteropA','InteropB' } { 'IDENTIFIED' }
            default { 'PLAIN' }
        }
        & $dn @common -target:library "-out:$name.dll" "-define:$opt" "$PSScriptRoot/IdentityShapes.cs"
        if ($LASTEXITCODE) { throw "shapes $name" }
    }
    & $dn @common -target:library -out:Inputs.dll -r:L=Left.dll -r:R=Right.dll "$PSScriptRoot/IdentityInputs.cs"
    if ($LASTEXITCODE) { throw 'consumer' }
    & $dn @common -target:exe -out:Oracle.dll -r:Inputs.dll -r:Left.dll -r:Right.dll "-r:$refs/System.Console.dll" "$PSScriptRoot/IdentityOracle.cs"
    if ($LASTEXITCODE) { throw 'reader' }
    '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}' |
        Set-Content Oracle.runtimeconfig.json -Encoding ascii
    & $dn Oracle.dll 2> oracle.log | Set-Content expected.txt -Encoding ascii
    if ($LASTEXITCODE) { throw 'Microsoft process' }
    if ((Get-Content oracle.log -Raw).Trim() -cne 'InteropPoint equal=False equivalent=True') {
        throw 'the independent reference did not exercise type equivalence'
    }
    foreach ($name in 'System.Private.CoreLib','System.Runtime','System.Runtime.InteropServices','System.Collections') {
        Copy-Item -LiteralPath "$runtime/$name.dll" -Destination $work
    }
    & cl.exe /nologo /std:c++17 /EHsc /W4 /WX @flags "/I$source/src" "$PSScriptRoot/type_identity_test.cpp" /Fe:check.exe /link "$prefixPath/lib/novaclr.lib" bcrypt.lib
    if ($LASTEXITCODE) { throw 'test build' }
    Get-FileHash -Algorithm SHA256 -Path @('*.dll','expected.txt','check.exe',"$source/src/types/type_identity.h",
        "$prefixPath/lib/novaclr.lib") | Export-Csv hashes.csv
    & ./check.exe 2>&1 | Tee-Object measured.log
    if ($LASTEXITCODE) { throw 'type identity check' }
} finally {
    Pop-Location
}
