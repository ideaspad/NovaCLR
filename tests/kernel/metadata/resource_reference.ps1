# Generate one small PE with independent embedded records and capture the
# neutral resource bytes from the pinned Microsoft reference process.
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet'
)
$ErrorActionPreference = 'Stop'
$exe = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $exe
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$dest = (New-Item -ItemType Directory -Path $OutDir).FullName
$probe = Join-Path $dest 'ResourceReference.dll'
$sample = Join-Path $dest 'payload.bin'
$empty = Join-Path $dest 'empty.bin'
$reference = Join-Path $dest 'core-resource.bin'
[IO.File]::WriteAllBytes($sample, [byte[]](0, 1, 255, 128, 0))
[IO.File]::WriteAllBytes($empty, [byte[]]@())
& $exe $csc -nologo -noconfig -nostdlib+ -optimize+ '-langversion:14' -deterministic+ -warnaserror+ `
    "-r:$ref/System.Runtime.dll" "-r:$ref/System.Console.dll" -target:exe "-out:$probe" `
    "-resource:$sample,Tiny,public" "-resource:$empty,Empty,private" "$PSScriptRoot/ResourceReference.cs"
if ($LASTEXITCODE) { throw 'ResourceReference compilation failed' }
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$dest/ResourceReference.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
& $exe $probe $reference
if ($LASTEXITCODE) { throw 'Microsoft resource reference failed' }
Get-FileHash -Algorithm SHA256 -LiteralPath @($probe, $reference) |
    Select-Object Hash, Path | Export-Csv -LiteralPath "$dest/hashes.csv"
