# Generate two independent input images and a Microsoft-only observer.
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
$cases = Join-Path $dest 'LiteralCases.dll'
$mirror = Join-Path $dest 'LiteralMirror.dll'
$oracle = Join-Path $dest 'LiteralReference.dll'
$flags = @('-nologo', '-noconfig', '-nostdlib+', '-optimize+', '-langversion:14',
           '-deterministic+', '-warnaserror+', "-r:$ref/System.Runtime.dll")
& $exe $csc @flags '-target:library' "-out:$cases" "$PSScriptRoot/LiteralCases.cs"
if ($LASTEXITCODE) { throw 'LiteralCases compilation failed' }
& $exe $csc @flags '-target:library' '-define:MIRROR' "-out:$mirror" "$PSScriptRoot/LiteralCases.cs"
if ($LASTEXITCODE) { throw 'LiteralMirror compilation failed' }
& $exe $csc @flags '-target:exe' "-r:$ref/System.Console.dll" "-r:$cases" "-out:$oracle" "$PSScriptRoot/LiteralReference.cs"
if ($LASTEXITCODE) { throw 'LiteralReference compilation failed' }
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$dest/LiteralReference.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
$reference = & $exe $oracle
if ($LASTEXITCODE -or $reference.Count -ne 15) { throw 'Microsoft reference failed' }
$reference | Set-Content -LiteralPath "$dest/reference.txt" -Encoding utf8NoBOM
Get-FileHash -Algorithm SHA256 -LiteralPath @($cases, $mirror, $oracle) |
    Select-Object Hash, Path | Export-Csv -LiteralPath "$dest/hashes.csv"
$reference
