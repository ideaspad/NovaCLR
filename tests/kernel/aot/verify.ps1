# R6.1 isolated offline generator and linked scalar batch. Use x64 MSVC and
# PowerShell 7. No installed runtime, public host ABI or mixed execution here.
param(
    [string]$Dotnet = 'dotnet',
    [string]$OutDir = (Join-Path ([IO.Path]::GetTempPath()) ("nova-aot-" + [guid]::NewGuid()))
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false  # The rejection below must return 1.
$exe = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $exe
$repo = (Get-Item -LiteralPath "$PSScriptRoot/../../..").FullName
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
Write-Output "AOT work directory $work"
& "$repo/tests/kernel/reference/verify.ps1" -Dotnet $exe -OutDir "$work/inputs" | Out-Null
Copy-Item -LiteralPath "$work/inputs/original/KernelCases.dll", "$work/inputs/Probe.dll" -Destination $work
Copy-Item -LiteralPath "$work/inputs/original/Reference.runtimeconfig.json" -Destination "$work/Oracle.runtimeconfig.json"
$refs = Get-ChildItem -LiteralPath "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0" -Filter '*.dll' |
    Sort-Object Name | ForEach-Object { '-r:' + $_.FullName }
$csc = "$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll"
$cs = @('-nologo', '-noconfig', '-nostdlib+', '-langversion:14', '-optimize+', '-deterministic+', '-warnaserror+')
$cpp = @('/nologo', '/std:c++17', '/EHsc', '/utf-8', '/W4', '/WX', '/I', "$repo/src")
Push-Location -LiteralPath $work
try {
    & $exe $csc @cs @refs '-target:library' '-out:Variation.dll' "$PSScriptRoot/Variation.cs"
    if ($LASTEXITCODE) { throw 'Variation compilation failed' }
    & $exe $csc @cs @refs '-target:exe' '-out:Oracle.dll' '-r:KernelCases.dll' '-r:Probe.dll' '-r:Variation.dll' "$PSScriptRoot/Oracle.cs"
    if ($LASTEXITCODE) { throw 'Reference compilation failed' }
    & $exe ./Oracle.dll | Set-Content -LiteralPath expected.txt -Encoding utf8NoBOM
    if ($LASTEXITCODE) { throw 'Reference execution failed' }

    $verifier = @("$repo/src/il/verify.cpp", "$repo/src/il/borrow.cpp",
                  "$repo/src/il/decode.cpp", "$repo/src/il/facts.cpp",
                  "$repo/src/il/eh_verify.cpp", "$repo/src/il/transfer.cpp")
    & cl @cpp "$repo/tools/aot/kernel/compile.cpp" "$repo/tools/aot/kernel/emit.cpp" `
        "$repo/src/prepare/scalar.cpp" "$repo/src/aot/managed_ir.cpp" @verifier `
        "$repo/src/metadata/cli_image.cpp" "$repo/src/metadata/cli_signature.cpp" `
        "$repo/src/metadata/cli_tables.cpp" "$repo/src/metadata/cli_pe.cpp" /Fe:tool.exe
    if ($LASTEXITCODE) { throw 'Offline tool compilation failed' }
    & cl @cpp /I "$repo/tools/aot/kernel" "$PSScriptRoot/standalone_test.cpp" emit.obj managed_ir.obj /Fe:standalone_test.exe
    if ($LASTEXITCODE) { throw 'Standalone rejection test compilation failed' }
    & ./standalone_test.exe
    if ($LASTEXITCODE) { throw 'R2 transfers leaked through the standalone ABI' }
    $cases = (Get-FileHash KernelCases.dll -Algorithm SHA256).Hash
    $probe = (Get-FileHash Probe.dll -Algorithm SHA256).Hash
    $variant = (Get-FileHash Variation.dll -Algorithm SHA256).Hash
    $target = [Text.Encoding]::UTF8.GetBytes('win-x64/r1/i32/scalar-v1')
    $capabilities = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($target))
    $methods = @(
        'KernelCases.dll', $cases, 'Nova.Tests.KernelCases', 'Clamp', 'i32(i32)',
        'KernelCases.dll', $cases, 'Nova.Tests.KernelCases', 'Wrap', 'i32(i32)',
        'Probe.dll', $probe, 'Probe', 'Clamp', 'i32(i32,i32)',
        'Variation.dll', $variant, 'Variation', 'Hash', 'i32(i32,i32)',
        'Variation.dll', $variant, 'Variation', 'Mix', 'i32(i32,i32)',
        'Variation.dll', $variant, 'Variation', 'Zero', 'i32()'
    )
    & ./tool.exe Rejected.cpp $capabilities @methods Probe.dll $probe Probe ViaExtension 'i32(i32)' 2> rejected.txt
    if ($LASTEXITCODE -ne 1 -or (Test-Path Rejected.cpp)) { throw 'Unsupported call accepted or partially emitted' }
    if ((Get-Content -Raw rejected.txt).Trim() -notmatch 'token=100663298 IL=1$') {
        throw 'Expected rejection at the call in Probe.ViaExtension'
    }
    & ./tool.exe Generated.cpp $capabilities @methods
    if ($LASTEXITCODE) { throw 'Offline scalar generation failed' }
    foreach ($optimization in '/Od', '/O2') {
        # The consumer links only the emitted functions and batch validator.
        & cl @cpp $optimization /DNCR_AOT_STATIC_BINDINGS Generated.cpp `
            "$repo/src/aot/verified_batch.cpp" "$PSScriptRoot/consumer.cpp" /Fe:consumer.exe
        if ($LASTEXITCODE) { throw "Linked consumer compilation failed under $optimization" }
        & ./consumer.exe
        if ($LASTEXITCODE) { throw "Scalar AOT comparison failed under $optimization" }
    }
} finally {
    Pop-Location
}
