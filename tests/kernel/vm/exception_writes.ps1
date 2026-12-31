param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [switch]$DynamicBlock
)
$ErrorActionPreference = 'Stop'
$exe = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $exe
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$refs = Get-ChildItem $ref -Filter '*.dll' | Sort-Object Name | ForEach-Object { '-r:' + $_.FullName }
if (Test-Path -LiteralPath $OutDir) { throw 'Output directory must be new' }
$dest = (New-Item -ItemType Directory -Path $OutDir).FullName
$library = Join-Path $dest 'ExceptionWrites.dll'
$observer = Join-Path $dest 'ExceptionWritesReference.dll'
$flags = @('-nologo', '-noconfig', '-nostdlib+', '-optimize+', '-langversion:14', '-deterministic+', '-warnaserror+')
if ($DynamicBlock) { $flags += '-define:DYNAMIC_BLOCK' }
& $exe $csc @flags @refs '-target:library' "-out:$library" "$PSScriptRoot/ExceptionWrites.cs"
if ($LASTEXITCODE) { throw 'ExceptionWrites compilation failed' }
& $exe $csc @flags @refs '-target:exe' "-out:$observer" "-r:$library" "$PSScriptRoot/ExceptionWritesReference.cs"
if ($LASTEXITCODE) { throw 'Observer compilation failed' }
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable",' +
          '"framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
$configPath = Join-Path $dest 'ExceptionWritesReference.runtimeconfig.json'
Set-Content -LiteralPath $configPath -Value $config -Encoding utf8NoBOM
$rows = & $exe $observer
if ($LASTEXITCODE -or $rows.Count -ne 21) { throw 'Microsoft exception reference failed' }
$rows | Set-Content -LiteralPath (Join-Path $dest 'exception_writes.csv') -Encoding utf8NoBOM
Get-FileHash -Algorithm SHA256 -LiteralPath @($library, $observer) |
    Select-Object Hash, Path | Export-Csv -LiteralPath (Join-Path $dest 'exception_writes_hashes.csv')
$rows
