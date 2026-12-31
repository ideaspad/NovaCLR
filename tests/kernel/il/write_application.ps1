param(
    [Parameter(Mandatory)] [string] $Library,
    [Parameter(Mandatory)] [string] $OutDir,
    [Parameter(Mandatory)] [string] $Dotnet,
    [ValidateSet('Release','Debug')] [string] $Config = 'Release',
    [ValidateSet('on','off')] [string] $ManagedOptimization = 'on',
    [string] $Source = "$PSScriptRoot/../../.."
)
$ErrorActionPreference = 'Stop'
$lib = (Resolve-Path -LiteralPath $Library).Path
$sdk = Split-Path (Resolve-Path -LiteralPath $Dotnet).Path
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$runtime = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$include = (Resolve-Path -LiteralPath "$Source/src").Path
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$out = (New-Item -ItemType Directory -Path $OutDir).FullName
New-Item -ItemType Directory -Path "$out/ref", "$out/impl" | Out-Null
Push-Location $out
try {
    $optimization = if ($ManagedOptimization -eq 'on') { '/optimize+' } else { '/optimize-' }
    $common = @($csc, '/nologo', '/deterministic+', '/nostdlib+', '/target:library', '/unsafe+', '/langversion:14',
                $optimization, '/warnaserror+', "/r:$ref/System.Runtime.dll")
    & "$sdk/dotnet.exe" @common /define:REFERENCE /out:ref/Supplier.dll "$PSScriptRoot/WriteSupplier.cs"
    if ($LASTEXITCODE) { throw 'Reference build failed' }
    & "$sdk/dotnet.exe" @common /out:impl/Supplier.dll "$PSScriptRoot/WriteSupplier.cs"
    if ($LASTEXITCODE) { throw 'Supplier build failed' }
    & "$sdk/dotnet.exe" @common /r:ref/Supplier.dll /out:Consumer.dll "$PSScriptRoot/WriteConsumer.cs"
    if ($LASTEXITCODE) { throw 'Consumer build failed' }
    & "$sdk/dotnet.exe" $csc /nologo /deterministic+ /nostdlib+ /langversion:14 /target:exe /warnaserror+ `
        "/r:$ref/System.Runtime.dll" "/r:$ref/System.Console.dll" /r:Consumer.dll /r:ref/Supplier.dll `
        /out:ref/WriteOracle.dll "$PSScriptRoot/WriteOracle.cs"
    if ($LASTEXITCODE) { throw 'Oracle build failed' }
    Copy-Item -LiteralPath Consumer.dll -Destination ref
    '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"},"rollForward":"Disable"}}' |
        Set-Content -Encoding utf8 ref/WriteOracle.runtimeconfig.json
    # Both suppliers guarantee First. Never execute a read of a missing
    # Second or a copy of a partially assigned Pair in the reference VM.
    Copy-Item -LiteralPath Consumer.dll,ref/WriteOracle.dll,ref/WriteOracle.runtimeconfig.json -Destination impl
    foreach ($version in 'ref', 'impl') {
        & "$sdk/dotnet.exe" "$out/$version/WriteOracle.dll" $version | Set-Content -Encoding utf8 "$out/$version/oracle.csv"
        if ($LASTEXITCODE) { throw "Reference comparison failed for $version" }
    }
    $options = @('/nologo', '/W4', '/WX', '/utf-8', '/EHsc', '/std:c++17', "/I$include")
    if ($Config -eq 'Release') {
        $options += @('/MD', '/O2', '/DNDEBUG')
    } else {
        $options += @('/MDd', '/Od', '/D_ITERATOR_DEBUG_LEVEL=0')
    }
    foreach ($test in 'write_summary_test','write_application') {
        & cl.exe @options "$PSScriptRoot/$test.cpp" $lib bcrypt.lib
        if ($LASTEXITCODE) { throw "Compile failed: $test" }
        & "$out/$test.exe" $out $runtime | Tee-Object -FilePath "$out/$test.log"
        if ($LASTEXITCODE) { throw "Execution failed: $test" }
    }
    foreach ($version in 'ref', 'impl') {
        $expected = Get-Content -LiteralPath "$out/$version/oracle.csv" | Select-Object -Skip 1
        if ($expected.Count -ne 39) { throw 'Incomplete reference output' }
        $rows = @(Get-Content -LiteralPath "$out/write_application.log" |
            Where-Object { $_.StartsWith("$version,") } |
            ForEach-Object { $_.Substring($version.Length + 1) })
        if ($rows.Count -ne $expected.Count -or
            (Compare-Object -ReferenceObject $expected -DifferenceObject $rows -CaseSensitive)) {
            throw "Runtime output mismatch for $version"
        }
    }
} finally {
    Pop-Location
}
