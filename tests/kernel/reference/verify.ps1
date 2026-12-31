# Microsoft reference only. Use PowerShell 7. No NovaCLR binaries are loaded.
param(
    [string]$Dotnet = 'dotnet',
    [string]$OutDir = (Join-Path ([IO.Path]::GetTempPath()) ("nova-observe-" + [guid]::NewGuid()))
)

$ErrorActionPreference = 'Stop'
$exe = (Get-Command $Dotnet -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
$root = Split-Path -Parent $exe
$repo = (Get-Item -LiteralPath "$PSScriptRoot/../../..").FullName
if (Test-Path -LiteralPath $OutDir) { throw "Use a new output directory" }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
& "$repo/docs/examples/kernel/reference.ps1" -Dotnet $exe -OutDir "$work/original"

$csc = Join-Path $root 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $root 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$refs = Get-ChildItem -LiteralPath $ref -Filter '*.dll' | Sort-Object Name | ForEach-Object { '-r:' + $_.FullName }
$options = @('-nologo', '-noconfig', '-nostdlib+', '-langversion:14', '-optimize+', '-deterministic+',
             '-warnaserror+', '-target:exe')
Copy-Item -LiteralPath "$repo/docs/examples/Probe/Program.cs" -Destination $work
Copy-Item -LiteralPath "$PSScriptRoot/Observations.cs" -Destination $work
Copy-Item -LiteralPath "$work/original/Reference.runtimeconfig.json" -Destination "$work/Observations.runtimeconfig.json"
Push-Location -LiteralPath $work
try {
    & $exe $csc @options @refs '-out:Probe.dll' Program.cs
    if ($LASTEXITCODE) { throw 'Two-argument fixture compilation failed' }
    & $exe $csc @options @refs '-out:Observations.dll' Observations.cs
    if ($LASTEXITCODE) { throw 'Observation program compilation failed' }
    $rows = foreach ($mode in 'inspect', 'default', 'object', 'string', 'early', 'late') {
        & $exe ./Observations.dll $mode ./original/KernelCases.dll ./Probe.dll
        if ($LASTEXITCODE) { throw "Failed in mode $mode" }
    }
    $rows | Set-Content -LiteralPath "$work/observations.txt" -Encoding utf8NoBOM
    Get-FileHash -Algorithm SHA256 -LiteralPath @('./Probe.dll', './Observations.dll', './original/KernelCases.dll') |
        Select-Object Hash, Path | Export-Csv -LiteralPath "$work/hashes.csv"
    $rows
} finally {
    Pop-Location
}
