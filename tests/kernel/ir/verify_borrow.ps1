#requires -Version 7.0
# Invoke with the exact source snapshot of the installed static library.
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$SourceRoot,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$Dotnet = 'dotnet',
    [string]$Compiler = 'cl.exe'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/../framework/process.ps1"
if (Test-Path -LiteralPath $OutDir) { throw 'Choose a fresh evidence directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$cl = (Get-Command $Compiler -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$fx = Join-Path $sdk 'shared/Microsoft.NETCore.App/10.0.14'
$lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
$include = (Get-Item -LiteralPath "$Prefix/include").FullName
$src = (Get-Item -LiteralPath "$SourceRoot/src").FullName
$hash = (Get-FileHash -LiteralPath $lib).Hash
$files = 'BorrowLinks.cs','BorrowCases.cs','BorrowOracle.cs','borrow_calls_test.cpp','borrow_test.cpp'
foreach ($name in $files) { Copy-Item -LiteralPath "$PSScriptRoot/$name" -Destination $work }
$options = @($csc, '-nologo','-noconfig','-nostdlib+','-langversion:14','-deterministic+',
    '-warnaserror+',"-r:$ref/System.Runtime.dll")
$flags = @('/nologo','/W4','/WX','/utf-8','/std:c++17','/EHsc',"/I$include","/I$src")
if ($Configuration -eq 'Debug') {
    $flags += '/MDd','/Od','/D_ITERATOR_DEBUG_LEVEL=0'
    $options += '-optimize-'
} else {
    $flags += '/MD','/O2','/DNDEBUG'
    $options += '-optimize+'
}
Invoke-FrameworkProcess $work 'library' $dn ($options + @(
    '-target:library','-out:BorrowLinks.dll','BorrowLinks.cs'))
Invoke-FrameworkProcess $work 'fixture' $dn ($options + @(
    '-target:library','-out:BorrowCases.dll','-r:BorrowLinks.dll','BorrowCases.cs'))
Invoke-FrameworkProcess $work 'oracle' $dn ($options + @('-target:exe','-out:BorrowOracle.dll',
    '-r:BorrowCases.dll',"-r:$ref/System.Console.dll",'BorrowOracle.cs'))
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$work/BorrowOracle.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
$inputs = @("$work/BorrowLinks.dll","$work/BorrowCases.dll","$fx/System.Private.CoreLib.dll","$fx/System.Runtime.dll")
$before = Get-FileHash -LiteralPath $inputs
Invoke-FrameworkProcess $work 'microsoft' $dn @('./BorrowOracle.dll')
foreach ($name in 'borrow_test','borrow_calls_test') {
    Invoke-FrameworkProcess $work "$name-build" $cl ($flags + @("$name.cpp",$lib,'bcrypt.lib',"/Fe$name.exe"))
}
Invoke-FrameworkProcess $work 'checked' "$work/borrow_test.exe"
Invoke-FrameworkProcess $work 'candidate' "$work/borrow_calls_test.exe" @(
    $fx,'BorrowCases.dll','BorrowLinks.dll')
$expected = Get-Content -LiteralPath "$work/microsoft.stdout" | Sort-Object
$observed = Get-Content -LiteralPath "$work/candidate.stdout" | Sort-Object
$methods = 'Caller','Choice','Array','Field','Hidden','Project','Mixed','Receiver','LocalRead',
    'Reassign','Interior','Updated','Wrap','Slice','Split','Conditional','Detached','Maybe'
$keys = foreach ($name in $methods) { foreach ($x in -17,0,6,15) { "$name,$x" } }
$referenceKeys = foreach ($line in $expected) {
    if ($line -notmatch '^([A-Za-z]+,-?[0-9]+),-?[0-9]+$') { throw "Unexpected line $line" }
    $Matches[1]
}
if (Compare-Object $keys $referenceKeys) { throw 'Missing or duplicate reference case' }
if (Compare-Object $expected $observed) { throw 'Cross-assembly differential mismatch' }
if ((Get-FileHash -LiteralPath $lib).Hash -ne $hash -or
    (Compare-Object $before (Get-FileHash -LiteralPath $inputs) -Property Hash,Path)) {
    throw 'Library or managed input changed during the check'
}
[pscustomobject]@{
    Executor = 'NovaCLR'
    Target = 'win-x64'
    Configuration = $Configuration
    Backend = 'interpreter'
    Library = $hash
    Images = $before
    Cases = $observed.Count
} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath "$work/summary.json" -Encoding utf8NoBOM
Write-Output "Borrow verification and $($observed.Count) independent managed cases passed ($Configuration)"
