#requires -Version 7.0
# Both assemblies are ordinary C# inputs. Compile users against a permissive
# declaration, then run both engines against the same stricter provider.
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$Dotnet = 'dotnet'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$runtime = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$compiler = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$references = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$prefixPath = (Resolve-Path $Prefix).Path
$crt = if ($Configuration -eq 'Debug') { '/MDd' } else { '/MD' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
Push-Location $work
try {
    # Preserve the local signature that first needs the cross-image constraint.
    $common = @($compiler, '-nologo', '-noconfig', '-nostdlib+', '-langversion:14',
                '-warnaserror+', '-deterministic+', '-optimize-', "-r:$references/System.Runtime.dll")
    New-Item -ItemType Directory -Path compile | Out-Null
    & $dn @common -target:library -out:compile/Contracts.dll "$PSScriptRoot/RecursiveContracts.cs"
    if ($LASTEXITCODE) { throw 'reference contract' }
    & $dn @common -target:library -out:Cases.dll -r:compile/Contracts.dll "$PSScriptRoot/RecursiveCases.cs"
    if ($LASTEXITCODE) { throw 'consumer' }
    & $dn @common -target:library -define:STRICT -out:Contracts.dll "$PSScriptRoot/RecursiveContracts.cs"
    if ($LASTEXITCODE) { throw 'strict implementation' }
    & $dn @common -target:exe -out:Oracle.dll -r:Cases.dll -r:Contracts.dll "-r:$references/System.Console.dll" "$PSScriptRoot/RecursiveOracle.cs"
    if ($LASTEXITCODE) { throw 'reference executable' }
    '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}' |
        Set-Content Oracle.runtimeconfig.json -Encoding ascii
    $expected = @(& $dn Oracle.dll)
    if ($LASTEXITCODE -or $expected.Count -ne 39) { throw 'Microsoft reference' }
    $expected | Set-Content expected.csv -Encoding ascii
    foreach ($name in 'System.Private.CoreLib','System.Runtime','System.Collections') {
        Copy-Item -LiteralPath "$runtime/$name.dll" -Destination $work
    }
    & cl.exe /nologo /TC /std:c11 /W4 /WX $crt "/I$prefixPath/include" "$PSScriptRoot/recursive_host.c" /Fe:client.exe /link "$prefixPath/lib/novaclr.lib" bcrypt.lib
    if ($LASTEXITCODE) { throw 'host build' }
    Get-FileHash -Algorithm SHA256 -Path @('*.dll','compile/Contracts.dll','expected.csv','client.exe',
        "$prefixPath/lib/novaclr.lib", "$prefixPath/include/novaclr/api.h") | Export-Csv hashes.csv
    foreach ($order in 'forward','reverse') {
        $actual = @(& ./client.exe $order 2> "$order.err")
        $actual | Set-Content "$order.csv" -Encoding ascii
        if ($LASTEXITCODE -or $actual.Count -ne 39) { throw "incomplete $order" }
        $positive = 0
        $invalid = 0
        $unsupported = 0
        foreach ($row in $expected) {
            $method, $inputValue, $value = $row.Split(',')
            if ($method -in 'MissingEdge','MissingFlag','TypeGrowth','MutualGrowth','BaseGrowth') {
                if ($value -cne 'TypeLoadException') { throw "reference accepted $row" }
                $value = 'status=5'
                ++$invalid
            } elseif ($method -eq 'MethodGrowth') {
                # The reference can execute a finite runtime prefix. The R5
                # fixed graph cannot promise finite instantiations here.
                if ($value -notmatch '^-?[0-9]+$') { throw "reference rejected $row" }
                $value = 'status=8'
                ++$unsupported
            } else {
                ++$positive
            }
            $wanted = "$method,$inputValue,$value"
            if ($actual -cnotcontains $wanted) { throw "$order missing $wanted" }
        }
        if ($positive -ne 21 -or $invalid -ne 15 -or $unsupported -ne 3) { throw 'wrong denominator' }
        "$order values=$positive earlyBadImage=$invalid guardedGrowthUnsupported=$unsupported"
    }
} finally {
    Pop-Location
}
