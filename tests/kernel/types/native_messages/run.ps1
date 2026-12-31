#requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Install,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [string]$Python = 'python',
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release'
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$py = (Get-Command $Python -CommandType Application | Select-Object -First 1).Source
$src = (Get-Item -LiteralPath $Source).FullName
$installPath = (Get-Item -LiteralPath $Install).FullName
$lib = "$installPath/lib/novaclr.lib"
$net = Split-Path $dn
$fx = "$net/shared/Microsoft.NETCore.App/10.0.14"
$csc = "$net/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$net/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$opts = '-nologo','-noconfig','-nostdlib+','-langversion:14','-optimize+','-deterministic+','-warnaserror+',
        "-r:$ref/System.Runtime.dll","-r:$ref/System.Threading.Thread.dll"
$crt = if ($Configuration -eq 'Debug') { '/MDd','/D_ITERATOR_DEBUG_LEVEL=0','/Od' } else { '/MD','/O2' }
$hostSource = "$src/tests/kernel/coverage/csharp/host.c"
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
Push-Location $work
try {
    & $dn $csc @opts -target:library -out:Messages.dll "$PSScriptRoot/Messages.cs"
    if ($LASTEXITCODE) { throw 'Fixture failed' }
    & $dn $csc @opts -target:exe -out:Oracle.dll -r:Messages.dll "-r:$ref/System.Console.dll" "$PSScriptRoot/Oracle.cs"
    if ($LASTEXITCODE) { throw 'Reference build failed' }
    '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"},"rollForward":"Disable"}}' |
        Set-Content Oracle.runtimeconfig.json -Encoding ascii
    & $dn ./Oracle.dll | Set-Content oracle.tsv -Encoding ascii
    if ($LASTEXITCODE) { throw 'Reference failed' }
    $trio = 'System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll'
    $files = $trio + 'System.Threading.Thread.dll'
    foreach ($dll in $files) { Copy-Item -LiteralPath "$fx/$dll" -Destination . }
    & cl.exe /nologo /EHsc /utf-8 /std:c++17 /W4 /WX @crt "/I$src/src" "$PSScriptRoot/signatures.cpp" /Fe:probe.exe /link $lib bcrypt.lib
    if ($LASTEXITCODE) { throw 'Metadata test build failed' }
    & ./probe.exe System.Private.CoreLib.dll | Tee-Object -FilePath declarations.txt
    if ($LASTEXITCODE) { throw 'Metadata test failed' }
    & cl.exe /nologo /TC /std:c11 /utf-8 /W4 /WX @crt /DFRAMEWORK "/I$installPath/include" $hostSource /Fe:host.exe /link $lib bcrypt.lib
    if ($LASTEXITCODE) { throw 'Host build failed' }
    $requests = Get-Content expected.tsv | ForEach-Object {
        $s = $_.Split("`t")
        "InitialMessage.Cases $($s[0]) $($s[1])"
    }
    $requests | & ./host.exe Messages.dll @files | Set-Content actual.tsv -Encoding utf8
    if ($LASTEXITCODE) { throw 'Framework execution failed' }
    $requests | & ./host.exe Messages.dll @trio | Set-Content trio.tsv -Encoding utf8
    if ($LASTEXITCODE) { throw 'Trio execution failed' }
    & $py -B "$PSScriptRoot/compare.py" "$fx/mscorrc.dll" | Tee-Object -FilePath summary.txt
    if ($LASTEXITCODE) { throw 'Evidence mismatch' }
    $inputs = @(Get-ChildItem -File $PSScriptRoot | ForEach-Object FullName) + @(Get-ChildItem -Name *.dll) +
        @($lib,$csc,$hostSource,"$fx/mscorrc.dll",'host.exe','probe.exe','declarations.txt','expected.tsv',
          'actual.tsv','trio.tsv','oracle.tsv','summary.txt')
    Get-FileHash -LiteralPath $inputs | Select-Object Path,Hash | Export-Csv -LiteralPath hashes.csv
} finally { Pop-Location }
