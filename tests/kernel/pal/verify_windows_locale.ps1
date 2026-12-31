#requires -Version 7.0
# Compare raw PAL inputs against independent Windows calls. The managed
# culture and fallback paths below are observations of CoreCLR only.
param(
    [Parameter(Mandatory)][string]$TestExe,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Dotnet = 'dotnet',
    [switch]$DefaultOnly
)
$ErrorActionPreference = 'Stop'
if ($DefaultOnly) {
    foreach ($key in 'INVARIANT','USENLS','APPLOCALICU','PREDEFINED_CULTURES_ONLY') {
        if (Test-Path -LiteralPath "Env:DOTNET_SYSTEM_GLOBALIZATION_$key") {
            throw "The reference process would inherit a globalization override ($key)"
        }
    }
}
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -Path $OutDir -ItemType Directory).FullName
$engine = (Get-Item -LiteralPath $TestExe).FullName
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path $dn -Parent
$ref = Join-Path $sdk 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
$csc = Join-Path $sdk 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$assembly = Join-Path $work 'WindowsLocale.dll'
& $dn $csc /nologo /unsafe /noconfig /nostdlib /target:exe "/out:$assembly" "/r:$ref/System.Runtime.dll" "/r:$ref/System.Console.dll" "/r:$ref/System.Runtime.InteropServices.dll" "$PSScriptRoot/WindowsLocale.cs"
if ($LASTEXITCODE) { throw 'Reference compilation failed' }
$options = @{
    tfm = 'net10.0'
    framework = @{name='Microsoft.NETCore.App'; version='10.0.14'}
    rollForward = 'Disable'
}
$actual = @(& $engine)
$actual | Set-Content -LiteralPath "$work/native.log"
if ($LASTEXITCODE -or $actual.Count -ne 4) { throw 'Native locale test failed' }
$modes = if ($DefaultOnly) { 'default' } else { 'default','nls','invariant' }
foreach ($mode in $modes) {
    if ($mode -eq 'nls') { $options.configProperties = @{'System.Globalization.UseNls'=$true} }
    if ($mode -eq 'invariant') { $options.configProperties = @{'System.Globalization.Invariant'=$true} }
    @{runtimeOptions=$options} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath "$work/WindowsLocale.runtimeconfig.json"
    $expected = @(& $dn $assembly)
    $expected | Set-Content -LiteralPath "$work/$mode.log"
    if ($LASTEXITCODE -or $expected.Count -lt 8) { throw "Reference $mode failed" }
    for ($i=0; $i -lt 4; ++$i) {
        if ($expected[$i] -cne $actual[$i]) {
            throw "Line $i differs. Check Windows language changes and compare logs under $work"
        }
    }
    if ($mode -eq 'invariant' -and ($expected[4] -ne 'Invariant=True' -or
        $expected[6] -notmatch ' UI=\[\]' -or $expected[7] -ne 'fallback  neutral=- parents=True []')) {
        throw 'Expected the invariant culture only'
    }
    if ($mode -eq 'nls' -and $expected[5] -ne 'UseNls=True') { throw 'NLS not selected' }
    Write-Output "$mode $($expected[6]) $($expected[7])"
}
Write-Output "PAL and reference Windows queries agree. Evidence under $work"
