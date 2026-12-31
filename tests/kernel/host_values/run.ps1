#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$OutDir,
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$Reference,
    [Parameter(Mandatory)][string]$Framework,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$Compiler = 'cl.exe'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/../framework/process.ps1"
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$cl = (Get-Command $Compiler -CommandType Application | Select-Object -First 1).Source
$lib = (Get-Item "$Prefix/lib/novaclr.lib").FullName
$header = (Get-Item "$Prefix/include/novaclr/api.h").FullName
$include = Split-Path -Parent (Split-Path -Parent $header)
Copy-Item -LiteralPath "$PSScriptRoot/consumer.c","$Reference/Values.dll" -Destination $work
$files = @('System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll')
foreach ($file in $files) { Copy-Item -LiteralPath "$Framework/$file" -Destination $work }
$hashes = Import-Csv -LiteralPath "$Reference/hashes.csv"
foreach ($file in 'Values.dll','reference.stdout') {
    $record = @($hashes | Where-Object File -eq $file)
    $folder = if ($file -eq 'Values.dll') { $work } else { $Reference }
    if ($record.Count -ne 1 -or $record[0].Hash -cne (Get-FileHash "$folder/$file").Hash) {
        throw "Reference mismatch $file"
    }
}
$token = (Get-Content -LiteralPath "$Reference/token.txt" -Raw).Trim()
if ($token -cnotmatch '^06[0-9A-F]{6}$') { throw 'Expected an import MethodDef token' }
$flags = if ($Configuration -eq 'Release') { @('/MD','/O2','/DNDEBUG') } else { @('/MDd','/Od','/RTC1') }
Invoke-FrameworkProcess $work 'compile' $cl ($flags + @('/nologo','/W4','/WX','/utf-8','/TC','/std:c11',
    '/I',$include,'/sourceDependencies','headers.json','consumer.c','/Fe:consumer.exe','/link',$lib,'bcrypt.lib'))
$headers = (Get-Content -LiteralPath "$work/headers.json" -Raw | ConvertFrom-Json).Data.Includes
if ($headers -notcontains $header) { throw 'Incorrect installed header' }
Invoke-FrameworkProcess $work 'consumer' "$work/consumer.exe" @($token)
$expected = [IO.File]::ReadAllLines("$Reference/reference.stdout")
$observed = [IO.File]::ReadAllLines("$work/consumer.stdout")
if ($expected.Count -ne 14 -or $observed.Count -ne $expected.Count) { throw 'Bad result length' }
for ($i = 0; $i -lt $expected.Count; ++$i) {
    if ($expected[$i] -cne $observed[$i]) { throw "Mismatch $($expected[$i]) / $($observed[$i])" }
}
$inputs = @($header,$lib,$PSCommandPath,"$work/Values.dll","$work/consumer.c","$work/consumer.exe",
    "$work/consumer.stdout","$Reference/reference.stdout") + @($files | ForEach-Object { "$work/$_" })
Get-FileHash -LiteralPath $inputs | Select-Object Hash, @{Name='File';Expression={[IO.Path]::GetFileName($_.Path)}} |
    Export-Csv -LiteralPath "$work/hashes.csv"
Write-Host "C11 $Configuration matched all 14 records in $work"
