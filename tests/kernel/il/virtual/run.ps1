param(
    [Parameter(Mandatory)] [string] $Prefix,
    [Parameter(Mandatory)] [string] $OutDir,
    [Parameter(Mandatory)] [string] $Dotnet,
    [ValidateSet('Release','Debug')] [string] $Configuration = 'Release',
    [ValidateSet('on','off')] [string] $ManagedOptimization = 'on'
)
$ErrorActionPreference = 'Stop'
$install = (Resolve-Path -LiteralPath $Prefix).Path
$sdk = Split-Path (Resolve-Path -LiteralPath $Dotnet).Path
$dn = "$sdk/dotnet.exe"
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$out = (New-Item -ItemType Directory -Path $OutDir).FullName
Push-Location $out
try {
    $compile = @('/nologo','/std:c11','/TC','/W4','/WX','/utf-8',"/I$install/include")
    $compile += if ($Configuration -eq 'Debug') { @('/MDd','/Od') } else { @('/MD','/O2') }
    & cl.exe @compile "$PSScriptRoot/host.c" /Fe:host.exe /link "$install/lib/novaclr.lib" bcrypt.lib
    if ($LASTEXITCODE) { throw 'C11 client' }
    $opt = if ($ManagedOptimization -eq 'on') { '/optimize+' } else { '/optimize-' }
    $common = @($csc,'/nologo','/noconfig','/langversion:14','/warnaserror+','/deterministic+',
                '/nostdlib+','/unsafe+',$opt,"/r:$ref/System.Runtime.dll")
    foreach ($kind in 'CONTRACT','WRITTEN','READS','PARTIAL') {
        [void](New-Item -ItemType Directory -Path $kind)
        & $dn @common /target:library "/define:$kind" "/out:$kind/Contracts.dll" "$PSScriptRoot/Contracts.cs"
        if ($LASTEXITCODE) { throw "contracts $kind" }
    }
    & $dn @common /target:library /r:CONTRACT/Contracts.dll /out:Cases.dll "$PSScriptRoot/Cases.cs"
    if ($LASTEXITCODE) { throw 'Calls' }
    & $dn @common /target:exe /r:Cases.dll /r:CONTRACT/Contracts.dll "/r:$ref/System.Console.dll" /out:Oracle.dll "$PSScriptRoot/Oracle.cs"
    if ($LASTEXITCODE) { throw 'Oracle' }
    '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"},"rollForward":"Disable"}}' |
        Set-Content -LiteralPath Oracle.runtimeconfig.json -Encoding utf8
    foreach ($kind in 'CONTRACT','WRITTEN','READS','PARTIAL') {
        Copy-Item -LiteralPath Cases.dll,Oracle.dll,Oracle.runtimeconfig.json -Destination $kind
        foreach ($name in 'System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll') {
            Copy-Item -LiteralPath "$fx/$name" -Destination $kind
        }
        Push-Location $kind
        try {
            # Missing or incoming reads are never executed in the reference VM.
            $sample = if ($kind -in 'READS','PARTIAL') { 'good-only' } else { 'all' }
            $total = if ($sample -eq 'all') { 18 } else { 6 }
            & $dn Oracle.dll $sample > oracle.csv
            if ($LASTEXITCODE) { throw "Oracle $kind" }
            $expected = @(Get-Content -LiteralPath oracle.csv)
            if ($expected.Count -ne $total) { throw "Missing reference rows for $kind" }
            Get-FileHash -LiteralPath Cases.dll,Contracts.dll,Oracle.dll,oracle.csv |
                Export-Csv -LiteralPath inputs.csv
            foreach ($order in 'forward','reverse') {
                & "$out/host.exe" $order $sample > "$order.csv" 2> "$order.err"
                if ($LASTEXITCODE) { throw "$order $kind" }
                $rows = @(Get-Content -LiteralPath "$order.csv")
                if ($rows.Count -ne $total -or ($rows -join ',') -cne ($expected -join ',')) {
                    throw "Wrong results for $order $kind"
                }
                $errors = @(Get-Content -LiteralPath "$order.err")
                if ($errors.Count -ne 18 - $total) { throw "Missing refusal for $order $kind" }
                "$kind $order $total matches, $($errors.Count) expected pre-execution rejections"
            }
        } finally { Pop-Location }
    }
} finally { Pop-Location }
