# Run from PowerShell 7. All outputs go to a new directory outside the checkout.
param(
    [string]$Dotnet = 'dotnet',
    [string]$OutDir = (Join-Path ([IO.Path]::GetTempPath()) ("nova-reference-" + [guid]::NewGuid()))
)

$ErrorActionPreference = 'Stop'
$exe = (Get-Command $Dotnet -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
$root = Split-Path -Parent $exe
$csc = Join-Path $root 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $root 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$fx = Join-Path $root 'shared/Microsoft.NETCore.App/10.0.14'
foreach ($item in $csc, $ref, $fx) {
    if (!(Test-Path -LiteralPath $item)) { throw "Missing $item" }
}
if (Test-Path -LiteralPath $OutDir) { throw "Use a new directory: $OutDir" }
$out = (New-Item -ItemType Directory -Path $OutDir).FullName
Write-Host "Microsoft reference output $out"
$refs = Get-ChildItem -LiteralPath $ref -Filter '*.dll' | Sort-Object Name | ForEach-Object { '-r:' + $_.FullName }
$options = @('-nologo', '-noconfig', '-nostdlib+', '-langversion:14', '-optimize+', '-deterministic+', '-warnaserror+')
$cases = Join-Path $out 'KernelCases.dll'
$runner = Join-Path $out 'Reference.dll'
Push-Location -LiteralPath $PSScriptRoot
try {
    & $exe $csc @options @refs '-target:library' "-out:$cases" KernelCases.cs
    if ($LASTEXITCODE) { throw 'Fixture compilation failed' }
    & $exe $csc @options @refs '-target:exe' "-out:$runner" "-r:$cases" Reference.cs
    if ($LASTEXITCODE) { throw 'Reference compilation failed' }
    $config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
    Set-Content -LiteralPath (Join-Path $out 'Reference.runtimeconfig.json') -Value $config -Encoding utf8NoBOM
    $rows = & $exe $runner
    $exitCode = $LASTEXITCODE
    $rows | Set-Content -LiteralPath (Join-Path $out 'observed.csv') -Encoding utf8NoBOM
    if ($exitCode -ne 0 -or $rows.Count -ne 12) { throw "Reference failed: $exitCode" }
    Get-FileHash -Algorithm SHA256 -LiteralPath @($cases, $runner, $csc, (Join-Path $fx 'System.Private.CoreLib.dll')) |
        Select-Object Hash, Path | Export-Csv -LiteralPath (Join-Path $out 'hashes.csv')
    $rows
} finally {
    Pop-Location
}
