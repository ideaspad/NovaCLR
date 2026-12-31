#requires -Version 7.0
# x64 MSVC developer shell, .NET 10.0.403. Library and headers must match.
param(
    [Parameter(Mandatory)][string]$Library,
    [Parameter(Mandatory)][string]$Cases,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$Headers = "$PSScriptRoot/../../../src",
    [switch]$Fill,
    [switch]$Dispatch,
    [string]$Dotnet = 'dotnet',
    [string]$OutDir = (Join-Path ([IO.Path]::GetTempPath()) ("nova-mixed-" + [guid]::NewGuid()))
)
$ErrorActionPreference = 'Stop'
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$repo = (Get-Item -LiteralPath "$PSScriptRoot/../../..").FullName
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$cs = @("$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll", '-nologo', '-noconfig', '-nostdlib+',
        '-langversion:14', '-optimize+', '-deterministic+', '-warnaserror+', "-r:$ref/System.Runtime.dll")
$headers = (Get-Item -LiteralPath $Headers).FullName
$lib = (Get-Item -LiteralPath $Library).FullName
$cpp = @('/nologo','/std:c++17','/EHsc','/utf-8','/W4','/WX','/MP4',
         '/I',"$repo/src",'/I',$repo,'/I',$headers,'/I',"$headers/runtime")
if ($Configuration -eq 'Debug') { $cpp += '/Od','/MDd','/D_ITERATOR_DEBUG_LEVEL=0' } else { $cpp += '/O2','/MD','/DNDEBUG' }
$framework = "$sdk/shared/Microsoft.NETCore.App/10.0.14"
foreach ($dll in 'System.Private.CoreLib.dll','System.Runtime.dll','System.Collections.dll') {
    Copy-Item -LiteralPath "$framework/$dll" -Destination $work
}
Copy-Item -LiteralPath $Cases -Destination "$work/KernelCases.dll"
if ((Get-FileHash "$work/KernelCases.dll").Hash -ne
    '8D3B4D87A0B0453BF96A4BE896D2E06485EB28954AEE5F1538C9AAEBD1C148D3') {
    throw 'Rebuild the KernelCases.dll fixture with tests/kernel/reference/verify.ps1'
}
Write-Output "Mixed static execution evidence $work"
Push-Location -LiteralPath $work
try {
    foreach ($name in 'Calls.cs', 'Provider.cs') {
        Copy-Item -LiteralPath "$repo/tests/kernel/calls/$name" -Destination $work
    }
    & $dn @cs '-target:library' '-out:Provider.dll' Provider.cs
    if ($LASTEXITCODE) { throw 'Provider compilation failed' }
    & $dn @cs '-target:library' '-out:Calls.dll' '-r:Provider.dll' Calls.cs
    if ($LASTEXITCODE) { throw 'Calls compilation failed' }
    & $dn @cs '-target:library' '-unsafe+' '-out:Extra.dll' "$repo/tests/kernel/vm/CrossFrame.cs" "$PSScriptRoot/ReferenceReturn.cs" "$repo/tests/kernel/thread_static/ThreadStorage.cs" "$repo/tests/kernel/types/Reflect.cs" "$repo/tests/kernel/delegate/Cases.cs"
    if ($LASTEXITCODE) { throw 'Managed fixtures compilation failed' }
    Get-FileHash *.dll | Select-Object Hash,Path
    $units = @("$repo/src/aot/managed_ir.cpp", "$repo/src/aot/mixed_manifest.cpp",
               "$repo/src/runtime/mixed_calls.cpp", "$repo/tools/aot/kernel/emit.cpp",
               "$PSScriptRoot/generate.cpp", "$PSScriptRoot/managed_generate.cpp",
               "$PSScriptRoot/consumer.cpp", "$PSScriptRoot/managed_consumer.cpp")
    & cl @cpp /c @units
    if ($LASTEXITCODE) { throw 'Mixed tests compilation failed' }
    $shared = @('mixed_manifest.obj','managed_ir.obj',$lib,'bcrypt.lib')
    foreach ($tool in 'generate','managed_generate') {
        & link /nologo "/out:$tool.exe" "$tool.obj" emit.obj @shared
        if ($LASTEXITCODE) { throw 'Generator link failed' }
    }
    & ./generate.exe
    if ($LASTEXITCODE) { throw 'Mixed generation failed' }
    & cl @cpp generated.cpp consumer.obj mixed_calls.obj @shared /Fe:consumer.exe
    if ($LASTEXITCODE) { throw 'Mixed consumer compilation failed' }
    & ./consumer.exe
    if ($LASTEXITCODE) { throw 'Mixed execution failed' }
    $groups = @(
        @('KernelCases.dll','Nova.Tests.KernelCases','Interior',37,37,-9,-9),
        @('KernelCases.dll','Nova.Tests.KernelCases','Unwind',1,13,2147483647,51),
        @('Extra.dll','Mixed.ReferenceReturn','RoundTrip',30,37),
        @('Extra.dll','Mixed.ReferenceReturn','Delegate',30,37),
        @('Extra.dll','Mixed.ReferenceReturn','Indirect',30,37),
        @('Extra.dll','Kernel.Delegates.Entry','Virtual',30,53,-1,-14),
        @('Extra.dll','Reflect.Cases','AfterGc',30,30),
        @('Extra.dll','Nova.Tests.ThreadStorage','Step',2,121111),
        @('Extra.dll','Nova.Tests.ThreadStorage','Save',37,37),
        @('Extra.dll','Nova.Tests.CrossFrame','Search',1,1234,0,1235,2147483647,1235)
    )
    # Report these framework paths separately from the call/GC/EH bridge.
    if ($Fill) { $groups += ,@('KernelCases.dll','Nova.Tests.KernelCases','Fill',37,38) }
    if ($Dispatch) { $groups += ,@('KernelCases.dll','Nova.Tests.KernelCases','Dispatch',37,38) }
    foreach ($group in $groups) {
        $key = $group[0..2]
        & ./managed_generate.exe @key
        if ($LASTEXITCODE) { throw "Managed generation failed for $key" }
        $source = "generated_$($group[2]).cpp"
        Move-Item -LiteralPath managed_generated.cpp -Destination $source
        & cl @cpp $source managed_consumer.obj mixed_calls.obj @shared /Fe:managed.exe
        if ($LASTEXITCODE) { throw "Managed link failed for $key" }
        for ($i = 3; $i -lt $group.Count; $i += 2) {
            & ./managed.exe @key $group[$i] $group[$i+1]
            if ($LASTEXITCODE) { throw "Managed comparison failed for $key" }
        }
    }
} finally {
    Pop-Location
}
