#requires -Version 7.0
# From a Windows x64 MSVC developer shell. Use a fresh output directory.
# ./tests/kernel/vm/transfer/run.ps1 -Prefix $installed -OutDir $newPath -Case ArrayCopy
# -Case ReferenceCasts selects the second fixture and checks reference conversions.
# -Case Resize tests independent nonempty reference and nested struct array growth.
# -Case All runs the first fixture including Grow. Assignment runs the full second fixture.
# -ReferenceOnly builds the shared fixture and runs only the independent Microsoft process.
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Prefix,
    [string]$Dotnet = 'dotnet',
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [ValidateSet('Default','R9C2')][string]$Profile = 'Default',
    [ValidateSet('ArrayCopy','CopyReference','CopyData','Grow','All','Assignment',
                 'ReferenceCasts','Up','Down','DownAligned','Partial','InterfaceCast','Mismatch','Reliable',
                 'GrowNested','Resize','ResizeReference','ResizeNested')][string]$Case = 'ArrayCopy',
    [switch]$ReferenceOnly
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. "$PSScriptRoot/../../framework/process.ps1"
if (!$ReferenceOnly -and !$Prefix) { throw 'Specify an installed -Prefix or use -ReferenceOnly' }
if (Test-Path -LiteralPath $OutDir) { throw 'A new output directory is required' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
Write-Host "Transfer inputs and evidence: $work"
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$fx = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
$casts = @('Up','Down','DownAligned','Partial','InterfaceCast')
$resizes = @('ResizeReference','ResizeNested')
$extra = $casts + $resizes + @('Mismatch','Reliable','GrowNested')
$assignment = $Case -in 'Assignment','ReferenceCasts','Resize' -or $Case -in $extra
$source = if ($assignment) { 'Assignment.cs' } else { 'Transfer.cs' }
$methods = if ($assignment) { $extra } else { 'CopyReference','CopyData','Grow' }
foreach ($name in $source,'Reference.cs') {
    Copy-Item -LiteralPath "$PSScriptRoot/$name" -Destination $work
}
$flags = @($csc,'-nologo','-noconfig','-nostdlib+','-langversion:14','-optimize+',
    '-deterministic+','-warnaserror+',"-r:$ref/System.Runtime.dll","-r:$ref/System.Collections.dll")
if ($assignment) { $flags += '-define:ASSIGNMENT' }
Invoke-FrameworkProcess $work 'fixture' $dn ($flags + @('-target:library','-out:Transfer.dll',$source))
Invoke-FrameworkProcess $work 'oracle' $dn ($flags + @('-target:exe','-out:Reference.dll','-r:Transfer.dll',
    "-r:$ref/System.Console.dll","-r:$ref/System.Runtime.InteropServices.dll",'Reference.cs'))
$config = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
Set-Content -LiteralPath "$work/Reference.runtimeconfig.json" -Value $config -Encoding utf8NoBOM
Invoke-FrameworkProcess $work 'microsoft' $dn @('./Reference.dll')
$oracle = @(Import-Csv -LiteralPath "$work/microsoft.stdout")
if ($oracle.Count -ne 2 * $methods.Count) { throw 'Incomplete Microsoft observations' }
foreach ($name in 'System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll') {
    Copy-Item -LiteralPath "$fx/$name" -Destination $work
}
$inputs = @($PSCommandPath,$csc,"$PSScriptRoot/../../framework/process.ps1","$work/Reference.runtimeconfig.json") +
    @(Get-ChildItem -LiteralPath $work -File | Where-Object Extension -in '.dll','.cs' | Select-Object -ExpandProperty FullName)
if (!$ReferenceOnly) {
    $header = (Get-Item -LiteralPath "$Prefix/include/novaclr/api.h").FullName
    $lib = (Get-Item -LiteralPath "$Prefix/lib/novaclr.lib").FullName
    $include = Split-Path -Parent (Split-Path -Parent $header)
    $prefixRoot = Split-Path -Parent $include
    $cl = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
    Copy-Item -LiteralPath "$PSScriptRoot/../../novel/novel.c" -Destination $work
    $mode = if ($Configuration -eq 'Debug') { @('/MDd','/Od') } else { @('/MD','/O2') }
    $profileFlags = if ($Profile -eq 'R9C2') { @('/DNOVA_PROFILE_R9_C2') } else { @() }
    $argsC = @('/nologo','/TC','/std:c11','/W4','/WX','/utf-8','/sourceDependencies','consumer.json','/I',$include,
        '/DNOVA_FIXTURE_DLL="Transfer.dll"','/DNOVA_FIXTURE_TYPE="Unrelated.Transfer"') + $mode + $profileFlags +
        @('novel.c','/Fe:consumer.exe','/link',$lib,'bcrypt.lib')
    Invoke-FrameworkProcess $work 'consumer' $cl $argsC
    $deps = (Get-Content -LiteralPath "$work/consumer.json" -Raw | ConvertFrom-Json).Data.Includes
    if ($deps -notcontains $header) { throw 'Consumer missed installed header' }
    if (@($deps | Where-Object {
            $_.StartsWith($prefixRoot, [StringComparison]::OrdinalIgnoreCase) -and
            ![string]::Equals($_, $header, [StringComparison]::OrdinalIgnoreCase)
        }).Count -ne 0) {
        throw 'Consumer included non-public prefix header'
    }
    $repoSrcPath = Join-Path $PSScriptRoot '../../../../src'
    if (Test-Path -LiteralPath $repoSrcPath) {
        $repoSrc = (Get-Item -LiteralPath $repoSrcPath).FullName
        if (@($deps | Where-Object { $_.StartsWith($repoSrc, [StringComparison]::OrdinalIgnoreCase) }).Count -ne 0) {
            throw 'Consumer included private source header'
        }
    }
    $inputs += @($header,$lib,$cl,"$work/novel.c","$work/consumer.exe")
}
Get-FileHash -LiteralPath $inputs -Algorithm SHA256 |
    Select-Object Hash,@{Name='File';Expression={[IO.Path]::GetFileName($_.Path)}} |
    Export-Csv -LiteralPath "$work/inputs.csv" -Encoding utf8
if ($ReferenceOnly) {
    Write-Host 'Microsoft .NET 10.0.14 only. All inputs match the hand calculations.'
    return
}
foreach ($name in $methods) {
    if ($Case -notin 'All','Assignment',$name -and !($Case -eq 'ArrayCopy' -and $name -ne 'Grow') -and
        !($Case -eq 'ReferenceCasts' -and $name -in $casts) -and
        !($Case -eq 'Resize' -and $name -in $resizes)) { continue }
    $expected = @($oracle | Where-Object method -eq $name)
    if ($expected.Count -ne 2) { throw "Missing oracle rows for $name" }
    Invoke-FrameworkProcess $work $name "$work/consumer.exe" @($name,'37','-5')
    $observed = @(Import-Csv -LiteralPath "$work/$name.stdout")
    if ($observed.Count -ne 2 -or (Compare-Object $expected $observed -Property method,input,result -SyncWindow 0)) {
        throw "C11 results differ from the independent reference for $name"
    }
    Write-Host "NovaCLR $Configuration $name matches the two independent observations."
}
