# PowerShell 7, x64 Visual Studio developer environment. This internal test
# links the installed static library using private headers from the same build.
# SourceRoot may also be a source snapshot produced by the staging build.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$SourceRoot,
    [Parameter(Mandatory)][ValidateSet('Debug', 'Release')][string]$Configuration,
    [Parameter(Mandatory)][string]$Cases,
    [Parameter(Mandatory)][string]$Dotnet,
    [Parameter(Mandatory)][string]$OutDir
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$library = (Get-Item -LiteralPath (Join-Path $Prefix 'lib/novaclr.lib')).FullName
$private = (Get-Item -LiteralPath (Join-Path $SourceRoot 'src')).FullName
$inputDll = (Get-Item -LiteralPath $Cases).FullName
$exe = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$compiler = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
$runtime = Join-Path (Split-Path $exe) 'shared/Microsoft.NETCore.App/10.0.14'
$core = Join-Path $runtime 'System.Private.CoreLib.dll'
$facade = Join-Path $runtime 'System.Runtime.dll'
$collections = Join-Path $runtime 'System.Collections.dll'
$headers = @('vm/exception_driver.h', 'vm/exception_flow.h', 'vm/managed_heap.h',
             'runtime/call_driver.h', 'prepare/managed_plan.h') |
    ForEach-Object { Join-Path $private $_ }
$inputs = @($library, $inputDll, $core, $facade, $collections, $compiler) + $headers
foreach ($file in $inputs) {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing input $file" }
}
if (Test-Path -LiteralPath $OutDir) { throw 'Output directory must be new' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$native = (New-Item -ItemType Directory -Path (Join-Path $work 'native')).FullName
Get-FileHash -Algorithm SHA256 -LiteralPath $inputs |
    Select-Object Hash, Path | Export-Csv -LiteralPath "$work/inputs.csv"
Write-Host "EH verification $Configuration in $work"

# Keep the observers in separate directories. Only the input DLLs are passed
# to the native test drivers. The five resource-dependent calls remain blocked.
$cross = Join-Path $work 'exceptions'
$initializers = Join-Path $work 'initializers'
$literals = Join-Path $work 'literals'
& "$PSScriptRoot/exception_reference.ps1" -Cases $inputDll -Dotnet $exe -OutDir $cross | Out-Host
& "$PSScriptRoot/initializer_reference.ps1" -Dotnet $exe -OutDir $initializers | Out-Host
& "$PSScriptRoot/literal_reference.ps1" -Dotnet $exe -OutDir $literals | Out-Host

$public = (Get-Item -LiteralPath (Join-Path $Prefix 'include')).FullName
$flags = @('/nologo', '/W4', '/WX', '/utf-8', "/I$public")
if ($Configuration -eq 'Debug') {
    $flags += '/MDd', '/Od', '/Z7', '/RTC1'
} else {
    $flags += '/MD', '/O2', '/DNDEBUG'
}

$cpp = $flags
if ($Configuration -eq 'Debug') { $cpp += '/D_ITERATOR_DEBUG_LEVEL=0' }

function Invoke-EhDriver([string]$Name, [string[]]$Arguments, [string]$SourcePath = '') {
    $source = if ($SourcePath) { $SourcePath } else { Join-Path $PSScriptRoot "$Name.cpp" }
    Copy-Item -LiteralPath $source -Destination "$native/$Name.cpp"
    Push-Location -LiteralPath $native
    try {
        $objects = @()
        if ($Name -eq 'exception_driver_test') {
            Copy-Item -LiteralPath "$PSScriptRoot/exception_public.c" -Destination "$native/exception_public.c"
            & $compiler @flags /TC /std:c17 /c /sourceDependencies exception_public.includes.json exception_public.c |
                Tee-Object -FilePath 'exception_public.build.log' | Out-Host
            if ($LASTEXITCODE) { throw "C17 consumer failed to compile ($LASTEXITCODE)" }
            $header = Join-Path $public 'novaclr/api.h'
            $deps = Get-Content -Raw -LiteralPath 'exception_public.includes.json' | ConvertFrom-Json
            if ($deps.Data.Includes -notcontains $header) { throw "Wrong public header for C17 consumer" }
            $objects = @('exception_public.obj')
            Get-FileHash -Algorithm SHA256 -LiteralPath @('exception_public.c', $header, 'exception_public.obj') |
                Select-Object Hash, Path | Export-Csv -LiteralPath 'exception_public.hashes.csv'
        }
        & $compiler @cpp /std:c++17 /EHsc "/I$private" /sourceDependencies "$Name.includes.json" `
            "$Name.cpp" @objects $library bcrypt.lib |
            Tee-Object -FilePath "$Name.build.log" | Out-Host
        if ($LASTEXITCODE) { throw "$Name failed to compile or link ($LASTEXITCODE)" }
        $dependencies = Get-Content -Raw -LiteralPath "$Name.includes.json" | ConvertFrom-Json
        $used = @($dependencies.Data.Includes | Where-Object {
            $_.StartsWith($private + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)
        })
        if ($used -notcontains (Join-Path $private 'runtime/call_driver.h')) {
            throw "$Name did not use the selected private headers"
        }
        Get-FileHash -Algorithm SHA256 -LiteralPath @($source, "$native/$Name.exe") |
            Select-Object Hash, Path | Export-Csv -LiteralPath "$Name.hashes.csv"
        Get-FileHash -Algorithm SHA256 -LiteralPath $used |
            Select-Object Hash, Path | Export-Csv -LiteralPath "$Name.headers.csv"
        & "$native/$Name.exe" @Arguments 2>&1 | Tee-Object -FilePath "$Name.log" | Out-Host
        if ($LASTEXITCODE) { throw "$Name failed ($LASTEXITCODE)" }
    } finally {
        Pop-Location
    }
}

Invoke-EhDriver 'exception_driver_test' @("$cross/KernelCases.dll", "$cross/CrossFrame.dll", $runtime)
Invoke-EhDriver 'initializer_driver_test' @("$initializers/InitializerCases.dll", $runtime)
Invoke-EhDriver 'cooperative_initializer_test' @("$initializers/InitializerCases.dll", $runtime) (Join-Path $PSScriptRoot '../threading/cooperative_initializer_test.cpp')
Invoke-EhDriver 'literal_pool_test' @("$literals/LiteralCases.dll", "$literals/LiteralMirror.dll", $core, $facade)

$results = [Collections.Generic.List[object]]::new()
function Compare-EhRows([string]$Group, [string[]]$Expected, [string[]]$Actual) {
    if ($Expected.Count -ne $Actual.Count) { throw "Wrong result count for $Group" }
    for ($i = 0; $i -lt $Expected.Count; ++$i) {
        if ($Expected[$i] -cne $Actual[$i]) {
            throw "$Group row $i expected $($Expected[$i]), got $($Actual[$i])"
        }
        $results.Add([pscustomobject]@{
            Group = $Group
            Microsoft = $Expected[$i]
            NovaCLR = $Actual[$i]
            Result = 'Matched'
        })
    }
}

$driverLog = Get-Content -LiteralPath "$native/exception_driver_test.log"
$boundaries = @($driverLog | Where-Object { $_ -clike 'boundary,*' })
if ($boundaries.Count -ne 13) { throw 'Missing exception boundary assertions' }
$boundaries | Set-Content -LiteralPath "$work/boundaries.log" -Encoding utf8NoBOM
$observed = $driverLog | Where-Object { $_ -cnotlike 'boundary,*' } |
    ForEach-Object { $_ -replace ',filters=.*$', '' }
Compare-EhRows 'Exception' (Get-Content -LiteralPath "$cross/exception_reference.csv") $observed
Compare-EhRows 'Initializer' (Get-Content -LiteralPath "$initializers/observed.csv") (
    Get-Content -LiteralPath "$native/initializer_driver_test.log")
$literalRows = @(Get-Content -LiteralPath "$literals/reference.txt")
$literalLog = Get-Content -LiteralPath "$native/literal_pool_test.log"
$values = @($literalLog | ForEach-Object {
    if ($_ -cmatch '^[A-Za-z]+\(-?[0-9]+\)=(-?[0-9]+) core=') { $Matches[1] }
})
Compare-EhRows 'Literal' $literalRows[0..9] $values
foreach ($name in 'ResourceFallback', 'FillRange') {
    if (@($literalLog | Where-Object { $_ -clike "$name preparation:*" }).Count -ne 1) {
        throw "Missing preparation rejection for $name"
    }
}
foreach ($i in 10..14) {
    $results.Add([pscustomobject]@{
        Group = if ($i -lt 12) { 'ResourceFallback' } else { 'FillRange' }
        Microsoft = $literalRows[$i]
        NovaCLR = ''
        Result = 'UnsupportedAtPreparation'
    })
}
$results | Export-Csv -LiteralPath "$work/comparison.csv"
Write-Output "EH $Configuration OK. 22 matched, 13 boundary checks, 5 resource-dependent reference rows blocked at preparation."
