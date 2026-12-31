#requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][ValidateSet('Release','Debug')][string]$Configuration,
    [Parameter(Mandatory)][string]$OutDir,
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
$lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
$source = (Get-Item -LiteralPath "$PSScriptRoot/../../coverage/csharp/host.c").FullName
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$opts = '-nologo','-noconfig','-nostdlib+','-langversion:14','-optimize+','-deterministic+','-warnaserror+',
        "-r:$ref/System.Runtime.dll"
$flags = if ($Configuration -eq 'Debug') { '/MDd','/Od' } else { '/MD','/O2' }
Push-Location -LiteralPath $work
try {
    & $dn $csc @opts -target:library -out:Cases.dll "$PSScriptRoot/Cases.cs" "$PSScriptRoot/OwnerCases.cs"
    if ($LASTEXITCODE) { throw 'Fixture compilation failed' }
    & $dn $csc @opts -target:exe -out:Oracle.dll -r:Cases.dll "-r:$ref/System.Console.dll" "$PSScriptRoot/Oracle.cs"
    if ($LASTEXITCODE) { throw 'Reference compilation failed' }
    '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"},"rollForward":"Disable"}}' |
        Set-Content -LiteralPath Oracle.runtimeconfig.json -Encoding ascii
    & $dn Oracle.dll > expected.tsv
    if ($LASTEXITCODE) { throw 'Unexpected Microsoft result' }
    $rows = @(Get-Content expected.tsv)
    if ($rows.Count -ne 60 -or ($rows | Sort-Object -Unique).Count -ne 60) { throw 'Missing requested case' }
    & cl.exe /nologo /TC /std:c11 /utf-8 /W4 /WX /DFRAMEWORK @flags "/I$include" /sourceDependencies deps.json `
        $source /Fe:host.exe /link $lib bcrypt.lib 2>&1 | Tee-Object -FilePath build.log
    if ($LASTEXITCODE) { throw 'C11 host build failed' }
    $files = 'System.Private.CoreLib.dll','System.Runtime.dll'
    foreach ($file in $files) { Copy-Item -LiteralPath "$fx/$file" -Destination . }
    $rows | ForEach-Object { $a = $_.Split("`t"); $a[0].Replace('::',' ') + ' ' + $a[1] } |
        Set-Content -LiteralPath requests.txt -Encoding ascii
    Get-Content requests.txt | & ./host.exe Cases.dll @files > observed.tsv
    if ($LASTEXITCODE) { throw 'C11 host run failed' }
    $actual = @(Get-Content observed.tsv)
    $inputs = @($files) + @($lib, "$include/novaclr/api.h", $source, $PSCommandPath, $csc,
        "$PSScriptRoot/Cases.cs", "$PSScriptRoot/OwnerCases.cs", "$PSScriptRoot/Oracle.cs", 'Cases.dll','Oracle.dll',
        'requests.txt','expected.tsv','host.exe','observed.tsv')
    Get-FileHash -LiteralPath $inputs | Select-Object Hash,Path | Export-Csv -LiteralPath inputs.csv
    if ($rows.Count -ne $actual.Count) { throw 'Incomplete transcript' }
    for ($i = 0; $i -lt $rows.Count; $i++) {
        $e = $rows[$i].Split("`t")
        $a = $actual[$i].Split("`t")
        if ($a.Length -ne 15 -or $a[0] -cne $e[0] -or $a[1] -cne $e[1] -or
            $a[2] -cne 'invoke' -or $a[3] -cne '0' -or $a[4] -cne $e[2]) {
            throw "Mismatch at row $i. See $work/observed.tsv"
        }
    }
    # The Microsoft reference invokes each case. R5 currently lacks a proof
    # for these substitutions. Require refusal before writes and healthy reuse.
    $tests = @(
        @('ClosedSlots.Entry', 'Growth', 'Expanding recursion requires a guarded call'),
        @('ClosedSlots.Owners', 'Growth', 'Expanding recursion requires a guarded call'),
        @('ClosedSlots.Owners', 'Wrap', 'Unproven virtual owner substitution'),
        @('ClosedSlots.Owners', 'Duplicate', 'Unproven virtual owner substitution'),
        @('ClosedSlots.Owners', 'Constant', 'Unproven virtual owner substitution'),
        @('ClosedSlots.Owners', 'Variant', 'Unproven virtual owner substitution')
    )
    foreach ($test in $tests) {
        $owner, $method, $reason = $test
        $log = "$owner.$method.tsv"
        @("$owner Read 3", "$owner $method 2", "$owner Read 3") |
            & ./host.exe Cases.dll @files > $log
        if ($LASTEXITCODE) { throw "Refusal host run failed. See $log" }
        $observations = @(Get-Content -LiteralPath $log)
        if ($observations.Count -ne 3) { throw "Missing observations. See $log" }
        foreach ($i in 0,2) {
            $row = $observations[$i].Split("`t")
            if ($row.Length -ne 15 -or $row[0] -cne "${owner}::Read" -or $row[1] -ne '3' -or
                $row[2] -cne 'invoke' -or $row[3] -ne '0' -or $row[4] -ne '3') {
                throw "Early refusal altered the static increment. See $log"
            }
        }
        $r = $observations[1].Split("`t")
        if ($r.Length -ne 15 -or $r[0] -cne "${owner}::$method" -or $r[1] -ne '2' -or
            $r[2] -cne 'invoke' -or $r[3] -ne '8' -or $r[4] -ne '-' -or $r[5] -ne '8' -or
            $r[9] -ne '0' -or $r[10] -ne '0' -or $r[11] -ne '1' -or $r[12] -ne '1' -or
            $r[13] -cne $reason) {
            throw "Reassess unsupported substitution. See $work/$log"
        }
    }
    $src = (Get-Item -LiteralPath "$PSScriptRoot/../../../../src").FullName
    $cpp = if ($Configuration -eq 'Debug') { '/MDd','/Od','/D_ITERATOR_DEBUG_LEVEL=0','/RTC1' }
           else { '/MD','/O2','/DNDEBUG' }
    & cl.exe /nologo /EHsc /std:c++17 /utf-8 /W4 /WX @cpp "/I$src" /sourceDependencies owner.json `
        "$PSScriptRoot/owner_map.cpp" /Fe:owner.exe /link $lib bcrypt.lib 2>&1 | Tee-Object -FilePath owner-build.log
    if ($LASTEXITCODE) { throw 'Owner proof driver build failed' }
    & ./owner.exe Cases.dll @files 2>&1 | Tee-Object -FilePath owner.log
    if ($LASTEXITCODE) { throw 'Owner proof driver failed' }
    $evidence = @("$PSScriptRoot/owner_map.cpp",'owner.exe','owner.log') +
        @(Get-ChildItem -File -Filter 'ClosedSlots.*.tsv' | Select-Object -ExpandProperty FullName)
    Get-FileHash -LiteralPath $evidence | Select-Object Hash,Path | Export-Csv -LiteralPath owners.csv
    Write-Output "Generic virtual dispatch matched $($actual.Count) requests in $Configuration"
    Write-Output "$($tests.Count) finite Microsoft invocations remain unsupported before the first write"
} finally {
    Pop-Location
}
