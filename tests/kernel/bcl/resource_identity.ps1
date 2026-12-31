param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet'
)
$ErrorActionPreference = 'Stop'
$exe = (Get-Command $Dotnet -CommandType Application).Source
$sdk = Split-Path $exe
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$dir = (New-Item -ItemType Directory -Path $OutDir).FullName
$satellite = (New-Item -ItemType Directory -Path "$dir/zh-CN").FullName
$common = @('-nologo', '-noconfig', '-nostdlib+', '-optimize+', '-langversion:14',
            '-deterministic+', '-warnaserror+', "-r:$ref/System.Runtime.dll")
$name = 'Pi.π.中.🍎.é'
foreach ($dest in @($dir, $satellite)) {
    $flags = @()
    $payload = [byte[]](11, 22, 33)
    if ($dest -eq $satellite) {
        $flags += '-define:SATELLITE'
        $payload[0] = 99
    }
    [IO.File]::WriteAllBytes("$dest/sample.bin", $payload)
    & $exe $csc @common @flags -target:library "-out:$dest/ResourceCases.dll" `
        "-resource:$dest/sample.bin,$name,public" "$PSScriptRoot/ResourceCases.cs"
    if ($LASTEXITCODE) { throw 'ResourceCases compilation failed' }
}
& $exe $csc @common "-r:$ref/System.Console.dll" "-r:$dir/ResourceCases.dll" -target:exe `
    "-out:$dir/ResourceOracle.dll" "$PSScriptRoot/ResourceOracle.cs"
if ($LASTEXITCODE) { throw 'ResourceOracle compilation failed' }
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$dir/ResourceOracle.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
& $exe "$dir/ResourceOracle.dll" "$satellite/ResourceCases.dll" | Tee-Object "$dir/reference.log"
if ($LASTEXITCODE) { throw 'Microsoft reference failed' }
