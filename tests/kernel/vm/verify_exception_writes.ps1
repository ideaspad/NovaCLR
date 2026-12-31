# Run each suite independently. Dynamic exercises a stack buffer instead of
# a heap object. An unsupported closure is always a failed suite.
# PowerShell 7 in an MSVC x64 developer environment. Example from the repo:
# ./tests/kernel/vm/verify_exception_writes.ps1 -Prefix $sdk -SourceRoot . `
#     -Configuration Release -Suite Dispatch -Dotnet $dn -OutDir "$work/dispatch"
# Use a fresh directory for every suite and build. The Microsoft reference
# needs SDK 10.0.403 and runtime 10.0.14. Native programs read the DLL only.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$SourceRoot,
    [Parameter(Mandatory)][ValidateSet('Debug', 'Release')][string]$Configuration,
    [Parameter(Mandatory)][ValidateSet('Dispatch', 'Dynamic', 'Range')][string]$Suite,
    [Parameter(Mandatory)][string]$Dotnet,
    [Parameter(Mandatory)][string]$OutDir
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$Suite = switch ($Suite) {
    'Range' { 'Range' }
    'Dynamic' { 'Dynamic' }
    'Dispatch' { 'Dispatch' }
}
$library = (Get-Item -LiteralPath (Join-Path $Prefix 'lib/novaclr.lib')).FullName
$private = (Get-Item -LiteralPath (Join-Path $SourceRoot 'src')).FullName
$public = (Get-Item -LiteralPath (Join-Path $Prefix 'include')).FullName
$compiler = (Get-Command cl.exe -CommandType Application | Select-Object -First 1).Source
$exe = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$runtime = Join-Path (Split-Path $exe) 'shared/Microsoft.NETCore.App/10.0.14'
$source = Join-Path $PSScriptRoot 'exception_writes_test.cpp'
$consumer = (Get-Item -LiteralPath "$PSScriptRoot/../coverage/csharp/host.c").FullName
$header = (Get-Item -LiteralPath "$public/novaclr/api.h").FullName
$framework = @("$runtime/System.Private.CoreLib.dll", "$runtime/System.Runtime.dll", "$runtime/System.Collections.dll")
if (Test-Path -LiteralPath $OutDir) { throw 'Output directory must be new' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$files = @($compiler, $library, $source, $consumer, $header, "$private/vm/exception_flow.h",
           "$PSScriptRoot/ExceptionWrites.cs", "$PSScriptRoot/ExceptionWritesReference.cs",
           "$PSScriptRoot/exception_writes.ps1", "$PSScriptRoot/verify_exception_writes.ps1",
           "$private/runtime/call_driver.h") + $framework

$rows = & "$PSScriptRoot/exception_writes.ps1" -OutDir "$work/managed" -Dotnet $exe -DynamicBlock:($Suite -eq 'Dynamic')
$expected = switch ($Suite) {
    'Dispatch' { $rows | Where-Object { $_ -notlike 'Range,*' } }
    'Dynamic' { $rows | Where-Object { $_ -like 'Suspended,*' } }
    'Range' { $rows | Where-Object { $_ -like 'Range,*' } }
}
if (!$expected.Count) { throw "No reference rows for $Suite" }
$dll = Join-Path $work 'managed/ExceptionWrites.dll'
$files += $dll
$hashes = Get-FileHash -Algorithm SHA256 -LiteralPath $files
$hashes | Select-Object Hash, Path | Export-Csv -LiteralPath "$work/inputs.csv"
$flags = @('/nologo', '/W4', '/WX', '/utf-8', "/I$public")
if ($Configuration -eq 'Debug') {
    $flags += '/MDd', '/Od', '/Z7', '/RTC1', '/D_ITERATOR_DEBUG_LEVEL=0'
} else {
    $flags += '/MD', '/O2', '/DNDEBUG'
}

function Compare-PublicObservations([string[]]$Order, [string[]]$Observed, [string[]]$Origins) {
    if ($Observed.Count -ne $Order.Count) { throw 'Missing or extra C11 records' }
    for ($i = 0; $i -lt $Order.Count; ++$i) {
        $method, $arg, $result = $Order[$i].Split(',')
        $parts = $Observed[$i].Split([char]9)
        if ($parts.Count -ne 15 -or $parts[0] -cne "Nova.Tests.ExceptionWrites::$method" -or
            $parts[1] -cne $arg -or $parts[2] -cne 'invoke') { throw "C11 request mismatch at $i" }
        if ($result -ceq 'IndexOutOfRangeException') {
            # C11 reports the escape and the original throw site. The typed
            # driver separately proves the actual exception type and opcode.
            $site = 'origin={0:X8}+{1:X}' -f [uint32]$parts[6], [uint32]$parts[7]
            if ($parts[3] -ne '12' -or $parts[4] -ne '-' -or $parts[5] -ne '9' -or
                [uint64]$parts[9] -eq 0 -or $parts[10] -ne '3' -or $parts[11] -ne '1' -or
                $parts[12] -ne '1' -or $parts[14] -cne $dll -or $Origins.Count -ne 2 -or
                $Origins[0] -cne $site -or $Origins[1] -cne $site) { throw "Wrong C11 escape at $i" }
        } elseif ($parts[3] -ne '0' -or $parts[4] -cne $result) {
            throw "C11 mismatch for $($Order[$i]) with $($Observed[$i])"
        }
    }
}

Push-Location -LiteralPath $work
try {
    & $compiler @flags /std:c++17 /EHsc "/I$private" $source $library bcrypt.lib |
        Tee-Object -FilePath 'build.log' | Out-Host
    if ($LASTEXITCODE) { throw "Native driver build failed ($LASTEXITCODE)" }
    & $compiler @flags /TC /std:c11 /DFRAMEWORK /sourceDependencies public.json $consumer /link $library bcrypt.lib |
        Tee-Object -FilePath 'public.log' | Out-Host
    if ($LASTEXITCODE) { throw "C11 consumer build failed ($LASTEXITCODE)" }
    $used = (Get-Content -LiteralPath 'public.json' -Raw | ConvertFrom-Json).Data.Includes
    $privateUse = $used | Where-Object { $_.StartsWith("$private\", [StringComparison]::OrdinalIgnoreCase) }
    if ($used -notcontains $header -or $privateUse) {
        throw 'Wrong includes in C11 consumer'
    }
    $reverse = $expected.Clone()
    [array]::Reverse($reverse)
    $order = $expected + $reverse
    $requests = foreach ($row in $order) {
        $method, $arg, $result = $row.Split(',')
        "Nova.Tests.ExceptionWrites $method $arg"
    }
    Set-Content -LiteralPath 'public.in' -Value $requests -Encoding ascii
    $observed = @($requests | ./host.exe $dll @framework 2> public.err)
    $publicCode = $LASTEXITCODE
    Set-Content -LiteralPath 'public.tsv' -Value $observed -Encoding utf8NoBOM
    $actual = @(& ./exception_writes_test.exe $dll $runtime $Suite 2> native.err)
    $code = $LASTEXITCODE
    Set-Content -LiteralPath 'native.log' -Value $actual -Encoding utf8NoBOM
    Get-Content -LiteralPath 'native.err' | Out-Host
    foreach ($item in $hashes) {
        if ((Get-FileHash -Algorithm SHA256 -LiteralPath $item.Path).Hash -ne $item.Hash) {
            throw "Changed input $($item.Path)"
        }
    }
    if ($publicCode) { throw "$Suite C11 consumer failed ($publicCode)" }
    if ($code) { throw "$Suite native execution failed ($code)" }
    $origins = @(Get-Content -LiteralPath 'native.err' | Where-Object { $_ -like 'origin=*' })
    Compare-PublicObservations $order $observed $origins
    if ($actual.Count -ne 2 * $expected.Count) { throw "Unexpected $Suite result count" }
    for ($i = 0; $i -lt $actual.Count; ++$i) {
        $stress = [int]($i -ge $expected.Count)
        $row = $expected[$i % $expected.Count]
        if (!$actual[$i].StartsWith("$row,stress=$stress,", [StringComparison]::Ordinal)) {
            throw "Expected $row under stress=$stress, got $($actual[$i])"
        }
        $actual[$i]
    }
    Write-Host "$Configuration $Suite matched $($actual.Count) internal and $($observed.Count) C11 observations"
} finally {
    Pop-Location
}
