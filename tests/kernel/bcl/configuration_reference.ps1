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
$cases = Join-Path $dest 'ConfigurationCases.dll'
$oracle = Join-Path $dest 'ConfigurationReference.dll'
$flags = @('-nologo', '-noconfig', '-nostdlib+', '-optimize+', '-langversion:14',
           '-deterministic+', '-warnaserror+', "-r:$ref/System.Runtime.dll")
& $exe $csc @flags '-target:library' "-out:$cases" "$PSScriptRoot/ConfigurationCases.cs"
if ($LASTEXITCODE) { throw 'ConfigurationCases compilation failed' }
& $exe $csc @flags '-target:exe' '-define:REFERENCE' "-r:$ref/System.Console.dll" "-out:$oracle" "$PSScriptRoot/ConfigurationCases.cs"
if ($LASTEXITCODE) { throw 'ConfigurationReference compilation failed' }
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$dest/ConfigurationReference.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
$rows = foreach ($mode in 'default','early') {
    & $exe $oracle $mode
    if ($LASTEXITCODE) { throw 'Microsoft reference failed' }
}
$rows | Set-Content -LiteralPath "$dest/reference.txt" -Encoding utf8NoBOM
Get-FileHash -Algorithm SHA256 -LiteralPath @($cases, $oracle) |
    Select-Object Hash, Path | Export-Csv -LiteralPath "$dest/hashes.csv"
$rows
