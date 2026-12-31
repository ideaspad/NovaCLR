#requires -Version 7.0
# Rebuild the ordinary .NET oracle and inspect the element loads and stores in the VM.
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [switch]$Unoptimized,
    [switch]$Static
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new evidence directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $dn
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$framework = @('System.Private.CoreLib', 'System.Runtime', 'System.Collections') |
    ForEach-Object { "$fx/$_.dll" }
if ((Get-FileHash -LiteralPath $framework[0]).Hash -ne '69D56E12535D3A8F2F8F89AC8F97577E6DC788D26F2E7B69BE8FB5F6FF17FF28') {
    throw 'Unexpected framework identity'
}
$sourceRoot = (Get-Item -LiteralPath $Source).FullName
$prefixRoot = (Get-Item -LiteralPath $Prefix).FullName
$library = "$prefixRoot/lib/novaclr.lib"
$include = "$sourceRoot/src"
$compiler = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
$opt = if ($Unoptimized) { '-optimize-' } else { '-optimize+' }
$common = @('-nologo', '-warnaserror+', '-nostdlib+', '-noconfig', '-deterministic+', '-langversion:14',
            $opt, "-r:$ref/System.Runtime.dll")
$native = @('/nologo', '/utf-8', '/W4', '/WX')
if ($Configuration -eq 'Debug') { $native += '/MDd','/Od','/RTC1','/D_ITERATOR_DEBUG_LEVEL=0' }
else { $native += '/MD','/O2','/DNDEBUG' }

Push-Location $work
try {
    & $dn $csc @common -target:library -out:Copies.dll "$PSScriptRoot/Copies.cs"
    if ($LASTEXITCODE) { throw 'Copy fixture compilation failed' }
    & $dn $csc @common -target:exe -out:Reference.dll -r:Copies.dll "-r:$ref/System.Console.dll" "$PSScriptRoot/Reference.cs"
    if ($LASTEXITCODE) { throw 'Reference compilation failed' }
    $options = @{ runtimeOptions = @{ tfm='net10.0'; rollForward='Disable'
        framework=@{ name='Microsoft.NETCore.App'; version='10.0.14' } } }
    $options | ConvertTo-Json -Depth 3 | Set-Content Reference.runtimeconfig.json -Encoding utf8NoBOM
    & $dn Reference.dll > reference.txt
    if ($LASTEXITCODE) { throw 'Reference execution or hand calculation failed' }
    & $compiler @native /std:c++17 /EHsc "/I$include" "$PSScriptRoot/transfer_trace.cpp" /Fe:trace.exe /link $library bcrypt.lib
    if ($LASTEXITCODE) { throw 'Probe compilation failed' }
    & ./trace.exe Copies.dll $fx reference.txt > trace.txt 2> trace.err
    $result = $LASTEXITCODE
    Get-Content trace.txt,trace.err
    $paths = @($PSCommandPath,"$PSScriptRoot/Copies.cs","$PSScriptRoot/Reference.cs","$PSScriptRoot/transfer_trace.cpp",
        $dn,$csc,"$ref/System.Runtime.dll","$ref/System.Console.dll",$library,$compiler,
        'Copies.dll','Reference.dll','Reference.runtimeconfig.json','reference.txt','trace.exe','trace.txt','trace.err') + $framework
    Get-FileHash -LiteralPath $paths | Export-Csv -LiteralPath hashes.csv
    if ($result) { throw 'Incorrect element order or lifetime' }
    if ($Static) {
        $tool = "$prefixRoot/bin/ncr_aot.exe"
        foreach ($entry in 'FailureAt','ExactDown') {
            foreach ($selection in 'root','callees','all') {
                $name = "$entry-$selection"
                & $tool "$name.cpp" 77 managed $selection TransferOrder.Copies $entry 'i32(i32)' Copies.dll --framework @framework
                if ($LASTEXITCODE) { throw "Provider generation failed for $name" }
                & $compiler @native /std:c++17 /EHsc /c "/I$prefixRoot/share/novaclr" "$name.cpp"
                if ($LASTEXITCODE) { throw "Provider compilation failed for $name" }
                & link.exe /nologo "/out:$name.exe" transfer_trace.obj "$name.obj" $library bcrypt.lib
                if ($LASTEXITCODE) { throw "Provider link failed for $name" }
                & "./$name.exe" Copies.dll $fx reference.txt $entry > "$name.txt" 2> "$name.err"
                $result = $LASTEXITCODE
                Get-Content "$name.err"
                Get-FileHash -LiteralPath @($tool,"$name.cpp","$name.obj","$name.exe","$name.txt","$name.err") |
                    Export-Csv -LiteralPath "$name-hashes.csv"
                if ($result) { throw "Interpreter and provider differ for $name" }
                "$name matched element order, budget, exception paths and collections"
            }
        }
    }
} finally {
    Pop-Location
}
