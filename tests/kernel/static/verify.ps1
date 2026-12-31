#requires -Version 7.0
# Requires an installed Windows x64 SDK with NOVACLR_BUILD_AOT_TOOL=ON.
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$Cases,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$Dotnet = 'dotnet'
)
$ErrorActionPreference = 'Stop'
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$prefix = (Get-Item -LiteralPath $Prefix).FullName
$lib = (Get-Item -LiteralPath "$prefix/lib/novaclr.lib").FullName
$tool = (Get-Item -LiteralPath "$prefix/bin/ncr_aot.exe").FullName
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$flags = @('/nologo','/W4','/WX','/utf-8')
if ($Configuration -eq 'Debug') { $flags += '/Od','/MDd' } else { $flags += '/O2','/MD','/DNDEBUG' }
$private = @('/std:c++17','/EHsc','/c','/I',"$prefix/share/novaclr")
if ($Configuration -eq 'Debug') { $private += '/D_ITERATOR_DEBUG_LEVEL=0' }
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$cs = @("$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll", '-nologo', '-noconfig', '-nostdlib+',
        '-langversion:14', '-optimize+', '-deterministic+', '-warnaserror+', '-target:library',
        "-r:$ref/System.Runtime.dll")
$framework = @('System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll')
foreach ($name in $framework) {
    Copy-Item -LiteralPath "$sdk/shared/Microsoft.NETCore.App/10.0.14/$name" -Destination $work
}
Copy-Item -LiteralPath "$PSScriptRoot/host.c","$PSScriptRoot/observe.cpp",
    "$PSScriptRoot/retry.cpp","$PSScriptRoot/Versioned.cs","$PSScriptRoot/proof.cpp",
    "$PSScriptRoot/../bcl/TypeCases.cs",
    "$PSScriptRoot/../calls/Calls.cs","$PSScriptRoot/../calls/Provider.cs" -Destination $work
Copy-Item -LiteralPath $Cases -Destination "$work/KernelCases.dll"
if ((Get-FileHash "$work/KernelCases.dll").Hash -ne
    '8D3B4D87A0B0453BF96A4BE896D2E06485EB28954AEE5F1538C9AAEBD1C148D3') {
    throw 'Expected original KernelCases.dll from tests/kernel/reference/verify.ps1'
}

function Test-StaticConsumer([string]$Name, [string]$Mode, [string[]]$Objects,
                             [int]$Status, [int]$Entries) {
    & link.exe /nologo "/out:$Name.exe" host.obj @Objects $lib bcrypt.lib
    if ($LASTEXITCODE) { throw "Static link failed for $Name" }
    $output = & "./$Name.exe" $Mode $Status
    $exit = $LASTEXITCODE
    $output | Tee-Object -FilePath "$Name.log" | Out-Host
    $actual = @($output | Where-Object { $_ -like 'observed static entry *' }).Count
    if ($exit -or $actual -ne $Entries) { throw "$Name exit $exit, expected $Entries entries, observed $actual" }
}

function Test-StaticRetry {
    foreach ($variant in 'accepted','alternate') {
        New-Item -ItemType Directory -Path $variant | Out-Null
        $extra = @()
        if ($variant -eq 'alternate') { $extra += '-define:MOVED' }
        & $dn @cs "-out:$variant/Provider.dll" @extra Versioned.cs
        if ($LASTEXITCODE) { throw "Failed to build $variant dependency" }
        & $tool "$variant.cpp" 77 scalar all Sample.Calls Pending 'i32(i32)' Calls.dll "$variant/Provider.dll"
        if ($LASTEXITCODE) { throw "Failed to generate $variant provider" }
    }
    # Keep the second generated table private to this fixture. Both versions
    # use identical assembly, method and symbol identities.
    $rename = @(1..5 | ForEach-Object { "/Dncr_mixed_$_=alternate_$_" })
    & cl.exe @flags @private '/Dlinked_package=alternate_package' @rename alternate.cpp
    if ($LASTEXITCODE) { throw 'Failed to compile the alternate provider' }
    & cl.exe @flags @private retry.cpp
    if ($LASTEXITCODE) { throw 'Failed to compile retry consumer' }
    Test-StaticConsumer 'retry' 'retry' @('retry.obj','alternate.obj') 0 9
    $events = Get-Content -LiteralPath 'retry.log'
    if ($events[0] -ne 'corrected package sealed before first call' -or
        ($events[1..9] -join ',') -ne ((0,1,3,2,4,0,1,2,4 | ForEach-Object { "observed static entry $_" }) -join ',')) {
        throw 'Unexpected execution before seal, repeated initializer or incorrect generated entry sequence'
    }
}

function Test-GeneratedProvider([string]$Name, [string]$Mode, [string[]]$Inputs) {
    & $tool "$Name.cpp" 77 $Mode @Inputs
    if ($LASTEXITCODE) { throw "Failed to generate $Name" }
    # First link the untouched generated provider. Then build a separate
    # instrumented consumer with the same C11 host object.
    & cl.exe @flags @private "$Name.cpp"
    if ($LASTEXITCODE) { throw "Failed to compile $Name" }
    Test-StaticConsumer $Name $Mode @("$Name.obj") 0 0
    Copy-Item -LiteralPath "$Name.cpp" -Destination generated.cpp -Force
    & cl.exe @flags @private observe.cpp
    if ($LASTEXITCODE) { throw 'Observer compilation failed' }
    Test-StaticConsumer "$Name-observed" $Mode @('observe.obj') 0 2
}

Write-Host "Installed static consumer evidence $work"
Push-Location -LiteralPath $work
try {
    # An internal descriptor probe is separate from the public C11 consumer.
    & cl.exe @flags @private /I "$PSScriptRoot/../../../src" proof.cpp
    if ($LASTEXITCODE) { throw 'Failed to build the static proof probe' }
    & link.exe /nologo /out:proof.exe proof.obj $lib bcrypt.lib
    if ($LASTEXITCODE) { throw 'Failed to link the static proof probe' }
    & ./proof.exe | Tee-Object -FilePath proof.log
    if ($LASTEXITCODE) { throw 'Static proof mutation check failed' }
    & $dn @cs '-out:Provider.dll' Provider.cs
    if ($LASTEXITCODE) { throw 'Failed to build Provider' }
    & $dn @cs '-out:Calls.dll' '-r:Provider.dll' Calls.cs
    if ($LASTEXITCODE) { throw 'Failed to build Calls' }
    & cl.exe @flags /std:c11 /TC /c /I "$prefix/include" host.c
    if ($LASTEXITCODE) { throw 'C11 compilation failed' }
    Test-StaticConsumer 'absent' 'scalar' @() 8 0
    foreach ($selection in 'root','callees','all') {
        Test-GeneratedProvider "scalar-$selection" 'scalar' @(
            $selection,'Sample.Calls','Pending','i32(i32)','Calls.dll','Provider.dll')
    }
    foreach ($fault in 'BAD_SYMBOL','BAD_IMAGE','BAD_PROTOCOL') {
        & cl.exe @flags @private "/DTEST_$fault" observe.cpp
        if ($LASTEXITCODE) { throw "Fault build failed for $fault" }
        $status = @{BAD_SYMBOL=6; BAD_IMAGE=5; BAD_PROTOCOL=8}[$fault]
        Test-StaticConsumer "rejected-$fault" 'scalar' @('observe.obj') $status 0
    }
    Test-GeneratedProvider 'managed-root' 'managed' (@(
        'root','Nova.Tests.KernelCases','Interior','i32(i32)','KernelCases.dll','--framework') + $framework)
    Test-StaticRetry
    & $dn @cs '-out:Cross.dll' "$PSScriptRoot/../delegate/Cross.cs"
    if ($LASTEXITCODE) { throw 'Failed to build Cross' }
    & $tool cross.cpp 77 managed root Kernel.Delegates.Cross Invoke 'i32(i32)' Cross.dll --framework @framework
    if ($LASTEXITCODE) { throw 'Failed to generate Cross' }
    Copy-Item -LiteralPath cross.cpp -Destination generated.cpp -Force
    & cl.exe @flags @private observe.cpp
    if ($LASTEXITCODE) { throw 'Cross observer compilation failed' }
    Test-StaticConsumer 'cross' 'cross' @('observe.obj') 0 1
    & $dn @cs '-out:TypeCases.dll' TypeCases.cs
    if ($LASTEXITCODE) { throw 'Failed to build generic activation input' }
    & $tool factory.cpp 77 managed root TypeCases FactoryEqual 'i32(i32)' TypeCases.dll --framework System.Private.CoreLib.dll System.Runtime.dll
    if ($LASTEXITCODE) { throw 'Failed to prepare the activation closure' }
    Copy-Item -LiteralPath factory.cpp -Destination generated.cpp -Force
    & cl.exe @flags @private /DTEST_ACTIVATIONS observe.cpp
    if ($LASTEXITCODE) { throw 'Failed to build the activation probe' }
    Test-StaticConsumer 'factory' 'factory' @('observe.obj') 0 2
} finally {
    Pop-Location
}
