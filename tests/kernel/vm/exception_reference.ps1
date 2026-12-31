# Compile an independent test library and a separate Microsoft-only observer.
param(
    [Parameter(Mandatory)][string]$Cases,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet'
)
$ErrorActionPreference = 'Stop'
$exe = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $exe
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$refs = Get-ChildItem $ref -Filter '*.dll' | Sort-Object Name | ForEach-Object { '-r:' + $_.FullName }
if (Test-Path -LiteralPath $OutDir) { throw 'Output directory must be new' }
$dest = (New-Item -ItemType Directory -Path $OutDir).FullName
$kernel = Join-Path $dest 'KernelCases.dll'
Copy-Item -LiteralPath $Cases -Destination $kernel
$library = Join-Path $dest 'CrossFrame.dll'
$observer = Join-Path $dest 'ExceptionReference.dll'
$flags = @('-nologo', '-noconfig', '-nostdlib+', '-optimize+', '-langversion:14', '-deterministic+', '-warnaserror+')
& $exe $csc @flags @refs '-target:library' "-out:$library" "$PSScriptRoot/CrossFrame.cs"
if ($LASTEXITCODE) { throw 'CrossFrame compilation failed' }
& $exe $csc @flags @refs '-target:exe' "-out:$observer" "-r:$kernel" "-r:$library" "$PSScriptRoot/ExceptionReference.cs"
if ($LASTEXITCODE) { throw 'Observer compilation failed' }
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath (Join-Path $dest 'ExceptionReference.runtimeconfig.json') -Value $config -Encoding utf8NoBOM
$rows = & $exe $observer
if ($LASTEXITCODE -or $rows.Count -ne 7) { throw 'Microsoft exception reference failed' }
$rows | Set-Content -LiteralPath (Join-Path $dest 'exception_reference.csv') -Encoding utf8NoBOM
Get-FileHash -Algorithm SHA256 -LiteralPath @($kernel, $library, $observer) |
    Select-Object Hash, Path | Export-Csv -LiteralPath (Join-Path $dest 'exception_hashes.csv')
$rows
