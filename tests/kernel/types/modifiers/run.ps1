#requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Install,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release'
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$net = Split-Path $dn
$csc = "$net/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$net/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$net/shared/Microsoft.NETCore.App/10.0.14"
$sdk = (Get-Item -LiteralPath $Install).FullName
$root = (Get-Item "$PSScriptRoot/../../../..").FullName
$hostSource = "$root/tests/kernel/coverage/csharp/host.c"
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$opts = '-nologo','-noconfig','-nostdlib+','-langversion:14','-optimize+','-deterministic+',
        '-warnaserror+',"-r:$ref/System.Runtime.dll"
Push-Location $work
try {
    foreach ($assembly in 'Inputs','Shadow','Library') {
        & $dn $csc @opts -target:library "-out:$assembly.dll" "$PSScriptRoot/$assembly.cs"
        if ($LASTEXITCODE) { throw "Failed compilation of $assembly" }
    }
    New-Item -ItemType Directory changed | Out-Null
    & $dn $csc @opts -target:library -define:CHANGED -out:changed/Library.dll "$PSScriptRoot/Library.cs"
    if ($LASTEXITCODE) { throw 'Failed alternate signature' }
    & $dn $csc @opts -target:library -r:Library.dll -out:Consumer.dll "$PSScriptRoot/Consumer.cs"
    if ($LASTEXITCODE) { throw 'Failed consumer' }
    & $dn $csc @opts -target:exe -r:Inputs.dll "-r:$ref/System.Console.dll" -out:Reference.dll "$PSScriptRoot/Reference.cs"
    if ($LASTEXITCODE) { throw 'Failed reference runner' }
    '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"},"rollForward":"Disable"}}' |
        Set-Content -Encoding ascii Reference.runtimeconfig.json
    & $dn ./Reference.dll | Set-Content -Encoding ascii expected.txt
    if ($LASTEXITCODE -or @(Get-Content expected.txt).Count -ne 15) { throw 'Reference execution failed' }
    $crt = if ($Configuration -eq 'Debug') { '/D_ITERATOR_DEBUG_LEVEL=0','/MDd','/Od','/RTC1' } else { '/MD','/O2','/DNDEBUG' }
    $framework = 'System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll'
    foreach ($dll in $framework) { Copy-Item -LiteralPath "$fx/$dll" -Destination . }
    $lib = "$sdk/lib/novaclr.lib"
    & cl.exe /nologo /EHsc /utf-8 /std:c++17 /W4 /WX @crt "/I$root/src" "$PSScriptRoot/signature_test.cpp" /Fe:verify.exe /link $lib bcrypt.lib
    if ($LASTEXITCODE) { throw 'Internal comparison build failed' }
    & ./verify.exe
    if ($LASTEXITCODE) { throw 'Declaration comparison failed' }
    & cl.exe /nologo /TC /std:c11 /utf-8 /W4 /WX @crt /DFRAMEWORK "/I$sdk/include" $hostSource /Fe:compare.exe /link $lib bcrypt.lib
    if ($LASTEXITCODE) { throw 'C ABI comparison build failed' }
    $expected = @(Get-Content expected.txt)
    $expected | ForEach-Object { ($_ -split ' ')[0..2] -join ' ' } |
        & ./compare.exe Inputs.dll @framework | Set-Content -Encoding utf8 actual.tsv
    $rows = @(Get-Content actual.tsv)
    if ($LASTEXITCODE -or $rows.Count -ne $expected.Count) { throw 'Public invocation failed' }
    for ($i=0; $i -lt $rows.Count; ++$i) {
        $fields = $rows[$i].Split("`t")
        $spec = $expected[$i].Split(' ')
        if ($fields.Count -ne 15 -or $fields[0] -ne ($spec[0]+'::'+$spec[1]) -or $fields[1] -ne $spec[2] -or
            $fields[2] -ne 'invoke' -or $fields[3] -ne '0' -or $fields[4] -ne $spec[3]) {
            throw "Difference $($rows[$i])"
        }
    }
    $files = @(Get-ChildItem -File $PSScriptRoot | ForEach-Object FullName) + @(Get-ChildItem -Name *.dll) +
        @('changed/Library.dll','compare.exe','verify.exe','expected.txt','actual.tsv',$csc,$lib,$hostSource)
    Get-FileHash -LiteralPath $files | Select-Object Path,Hash | Export-Csv -LiteralPath hashes.csv
    Write-Host "Matched $($rows.Count) ordinary calls via C ABI"
} finally { Pop-Location }
