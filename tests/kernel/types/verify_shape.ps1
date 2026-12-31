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
        '-langversion:14', '-warnaserror+', '-deterministic+', '-optimize+', "-r:$refs/System.Runtime.dll")
    & $dn @common -unsafe+ -target:library -out:ShapeCases.dll "-r:$refs/System.Collections.dll" "$PSScriptRoot/ShapeCases.cs"
    if ($LASTEXITCODE) { throw 'ShapeCases' }
    $emit = @("-r:$refs/System.Console.dll", "-r:$refs/System.Reflection.Primitives.dll",
        "-r:$refs/System.Reflection.Emit.ILGeneration.dll", "-r:$refs/System.Reflection.Emit.Lightweight.dll")
    & $dn @common @emit -target:exe -out:ShapeOracle.dll "$PSScriptRoot/ShapeOracle.cs"
    if ($LASTEXITCODE) { throw 'ShapeOracle' }
    $framework = @{name='Microsoft.NETCore.App';version='10.0.14'}
    @{runtimeOptions=@{tfm='net10.0';rollForward='Disable';framework=$framework}} |
        ConvertTo-Json -Depth 4 | Set-Content ShapeOracle.runtimeconfig.json
    & $dn ShapeOracle.dll > expected.txt
    if ($LASTEXITCODE) { throw 'Microsoft oracle' }
    & cl /nologo /W4 /WX /utf-8 /std:c++17 /EHsc @flags "/I$source/src" "/I$source/include" `
        "$PSScriptRoot/instance_shape_test.cpp" /Fe:shape.exe /link "$prefixPath/lib/novaclr.lib" bcrypt.lib
    if ($LASTEXITCODE) { throw 'shape test build' }
    & ./shape.exe "$runtime/System.Private.CoreLib.dll" "$runtime/System.Runtime.dll" ShapeCases.dll `
        "$runtime/System.Collections.dll" > actual.txt
    if ($LASTEXITCODE) { throw 'instance shape' }
    $expected = Get-Content expected.txt
    $actual = Get-Content actual.txt
    if ($expected.Count -ne 57 -or ($actual -join "`n") -cne ($expected -join "`n")) { throw 'shape mismatch' }
    Write-Output "Checked 3 framework payloads, 54 instance offsets, GC roots and allocation refusals ($Configuration)"
} finally {
    Pop-Location
}
