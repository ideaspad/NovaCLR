# Native segment protocol in isolation. Uses real verified CIL plus synthetic
# member bindings. No assertion about DLL resolution or an installed runtime.
param(
    [string]$OutDir = (Join-Path ([IO.Path]::GetTempPath()) ("nova-segments-" + [guid]::NewGuid())),
    [string]$FrontendRoot = "$PSScriptRoot/../../.."
)

$ErrorActionPreference = 'Stop'
$repo = (Get-Item -LiteralPath "$PSScriptRoot/../../..").FullName
$front = (Get-Item -LiteralPath $FrontendRoot).FullName
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$tool = "$repo/tools/aot/kernel"
$cpp = @('/nologo', '/std:c++17', '/EHsc', '/utf-8', '/W4', '/WX', '/I', "$repo/src", '/I', "$front/src")
Push-Location -LiteralPath $work
try {
    $verifier = @("$front/src/il/verify.cpp", "$front/src/il/borrow.cpp",
                  "$front/src/il/decode.cpp", "$front/src/il/facts.cpp",
                  "$front/src/il/eh_verify.cpp", "$front/src/il/transfer.cpp")
    & cl @cpp /I $tool "$tool/emit.cpp" "$repo/src/aot/managed_ir.cpp" `
        "$PSScriptRoot/generate_segments.cpp" @verifier /Fe:generate_segments.exe
    if ($LASTEXITCODE) { throw 'Segment generator compilation failed' }
    & ./generate_segments.exe
    if ($LASTEXITCODE) { throw 'Segment emission failed' }
    foreach ($optimization in '/Od', '/O2') {
        & cl @cpp $optimization "$PSScriptRoot/segments_test.cpp" segments.cpp /Fe:segments_test.exe
        if ($LASTEXITCODE) { throw 'Generated segment compilation failed' }
        & ./segments_test.exe
        if ($LASTEXITCODE) { throw 'Native segment test failed' }
    }
} finally {
    Pop-Location
}
