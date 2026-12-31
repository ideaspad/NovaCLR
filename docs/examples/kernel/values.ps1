#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$Dotnet = 'dotnet'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $dn
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$include = (Get-Item -LiteralPath "$Prefix/include").FullName
$header = (Get-Item -LiteralPath "$include/novaclr/api.h").FullName
$library = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$oracle = (New-Item -ItemType Directory -Path "$work/oracle").FullName
$native = (New-Item -ItemType Directory -Path "$work/native").FullName
Copy-Item -LiteralPath "$PSScriptRoot/ValueCells.cs" -Destination $oracle
Copy-Item -LiteralPath "$PSScriptRoot/values.c" -Destination $native

# Build the user assembly once. Run a separate reference executable against it.
Push-Location $oracle
try {
    @'
using System;
using Examples;
object original = ValueCells.Create(40);
object alias = ValueCells.Alias(original);
int same = ValueCells.Same(original, alias);
ValueCells.Add(original, 2);
int value = ValueCells.Read(alias);
double mix = ValueCells.Mix(1.25f, 4294967297L, -0.5, -2, alias);
Console.WriteLine(FormattableString.Invariant($"same={same} value={value} mix={mix:F2}"));
'@ | Set-Content Reference.cs -Encoding utf8NoBOM
    $options = @($csc,'-nologo','-noconfig','-nostdlib+','-langversion:14','-optimize+',
                 '-warnaserror+','-deterministic+',"-r:$ref/System.Runtime.dll")
    & $dn @options -target:library -out:ValueCells.dll ValueCells.cs
    if ($LASTEXITCODE) { throw 'User assembly compilation failed' }
    & $dn @options -target:exe -out:Reference.dll -r:ValueCells.dll "-r:$ref/System.Console.dll" Reference.cs
    if ($LASTEXITCODE) { throw 'Reference compilation failed' }
    $runtime = @{ tfm='net10.0'; rollForward='Disable'
                  framework=@{ name='Microsoft.NETCore.App'; version='10.0.14' } }
    @{ runtimeOptions=$runtime } | ConvertTo-Json -Depth 3 | Set-Content Reference.runtimeconfig.json
    & $dn ./Reference.dll > reference.txt
    if ($LASTEXITCODE) { throw 'Reference failed' }
} finally { Pop-Location }

Copy-Item -LiteralPath "$oracle/ValueCells.dll" -Destination $native
if ((Get-FileHash "$native/ValueCells.dll").Hash -cne (Get-FileHash "$oracle/ValueCells.dll").Hash) {
    throw 'Reference and host must use the same user assembly'
}
foreach ($name in 'System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll') {
    Copy-Item -LiteralPath "$fx/$name" -Destination $native
}
Push-Location $native
try {
    $flags = if ($Configuration -eq 'Debug') { '/MDd','/Od','/RTC1' } else { '/MD','/O2','/DNDEBUG' }
    & cl.exe /nologo /TC /std:c11 /W4 /WX /utf-8 @flags "/I$include" /sourceDependencies headers.json values.c /link $library bcrypt.lib
    if ($LASTEXITCODE) { throw 'C11 host build failed' }
    $used = (Get-Content headers.json -Raw | ConvertFrom-Json).Data.Includes
    if ($used -notcontains $header) { throw 'Installed header not used' }
    & ./values.exe > actual.txt
    if ($LASTEXITCODE) { throw 'C11 host failed' }
    $expected = [IO.File]::ReadAllLines("$oracle/reference.txt")
    $actual = [IO.File]::ReadAllLines("$native/actual.txt")
    if ($expected.Count -ne 1 -or $actual.Count -ne 1 -or $expected[0] -cne $actual[0]) {
        throw "Reference mismatch in $work"
    }
    Get-FileHash -LiteralPath $header,$library,'values.c','values.exe','ValueCells.dll',
        'System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll','actual.txt' |
        Select-Object Hash,@{Name='File';Expression={[IO.Path]::GetFileName($_.Path)}} |
        Export-Csv "$work/hashes.csv"
    Write-Output $actual[0]
} finally { Pop-Location }
