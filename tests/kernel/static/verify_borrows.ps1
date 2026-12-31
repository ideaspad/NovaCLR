#requires -Version 7.0
# TASK-078 AOT + mixed interpreter parity, exhaustive budget-prefix, and NCB1
# borrow/field proof tamper verification. Requires an installed Windows x64 SDK
# built with NOVACLR_BUILD_AOT_TOOL=ON.
param(
    [Parameter(Mandatory)][string]$Prefix,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$Dotnet = 'dotnet'
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$dn = (Get-Command $Dotnet -CommandType Application | Select-Object -First 1).Source
$sdk = Split-Path -Parent $dn
$prefix = (Get-Item -LiteralPath $Prefix).FullName
$repo = (Get-Item -LiteralPath "$PSScriptRoot/../../..").FullName
$lib = (Get-Item -LiteralPath "$prefix/lib/novaclr.lib").FullName
$tool = (Get-Item -LiteralPath "$prefix/bin/ncr_aot.exe").FullName
if (Test-Path -LiteralPath $OutDir) { throw 'Use a fresh output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName

$flags = @('/nologo', '/W4', '/WX', '/utf-8')
if ($Configuration -eq 'Debug') { $flags += '/Od', '/MDd' } else { $flags += '/O2', '/MD', '/DNDEBUG' }
$private = @('/std:c++17', '/EHsc', '/c', '/I', "$prefix/share/novaclr")
if ($Configuration -eq 'Debug') { $private += '/D_ITERATOR_DEBUG_LEVEL=0' }

$ref = "$sdk/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
$cs = @("$sdk/sdk/10.0.403/Roslyn/bincore/csc.dll", '-nologo', '-noconfig', '-nostdlib+',
        '-langversion:14', '-optimize+', '-deterministic+', '-warnaserror+', '-target:library',
        "-r:$ref/System.Runtime.dll", "-r:$ref/System.Collections.dll")
$framework = @('System.Private.CoreLib.dll', 'System.Runtime.dll', 'System.Collections.dll')
foreach ($name in $framework) {
    Copy-Item -LiteralPath "$sdk/shared/Microsoft.NETCore.App/10.0.14/$name" -Destination $work
}
Copy-Item -LiteralPath "$PSScriptRoot/borrows_mixed.cpp" -Destination $work

Write-Host "TASK-078 AOT/mixed borrow evidence $work"
Push-Location -LiteralPath $work
try {
    & $dn @cs '-out:NullableBorrows.dll' "$repo/tests/kernel/bcl/NullableBorrows.cs"
    if ($LASTEXITCODE) { throw 'Failed to compile NullableBorrows.cs' }
    & $dn @cs '-out:RefCheck.dll' "$repo/tests/kernel/bcl/refcheck/Exercises.cs"
    if ($LASTEXITCODE) { throw 'Failed to compile refcheck/Exercises.cs' }

    # 1. Negative controls: ncr_aot must reject unproven borrow consumers and cycles cleanly.
    foreach ($neg in 'Restricted', 'RestrictedAlias', 'Cycle') {
        $outCpp = "neg-$neg.cpp"
        & $tool $outCpp 77 managed all Unrelated.Exercises $neg 'i32(i32)' NullableBorrows.dll --framework @framework 2> "neg-$neg.err"
        if ($LASTEXITCODE -ne 1 -or (Test-Path -LiteralPath $outCpp)) {
            throw "ncr_aot accepted or partially emitted negative case $neg"
        }
        Write-Host "Rejected negative AOT case ${neg}: $((Get-Content -Raw "neg-$neg.err").Trim())"
    }

    # 2. Full 4-mode parity + stress GC + budget-prefix sweep + NCB1 tamper suite.
    $cases = @(
        @{ Name='AddressOrder';      Dll='NullableBorrows.dll'; Runs=@('--budgets','0','11', '--budgets','13','0') },
        @{ Name='AddressNested';     Dll='NullableBorrows.dll'; Runs=@('--budgets','0','47', '--budgets','13','NRE') },
        @{ Name='AddressControlled'; Dll='NullableBorrows.dll'; Runs=@('--budgets','0','44', '--budgets','13','NRE') },
        @{ Name='AddressRelay';      Dll='NullableBorrows.dll'; Runs=@('--budgets','0','89', '--budgets','13','NRE') },
        @{ Name='AddressStable';     Dll='NullableBorrows.dll'; Runs=@('--budgets','0','71', '--run','1','70') },
        @{ Name='AddressZero';       Dll='NullableBorrows.dll'; Runs=@('--budgets','0','2',  '--budgets','13','NRE') },
        @{ Name='AddressNext';       Dll='NullableBorrows.dll'; Runs=@('--run','0','2',      '--run','13','NRE') },
        @{ Name='FieldCatch';        Dll='NullableBorrows.dll'; Runs=@('--budgets','0','11', '--budgets','13','100') },
        @{ Name='FieldRead';         Dll='NullableBorrows.dll'; Runs=@('--run','0','29',     '--run','13','NRE') },
        @{ Name='DefaultCase';       Dll='RefCheck.dll';        Runs=@('--budgets','5','6',  '--budgets','-3','-2') },
        @{ Name='Branch';            Dll='RefCheck.dll';        Runs=@('--budgets','0','1',  '--budgets','5','5') }
    )
    $id = 100
    foreach ($c in $cases) {
        $id += 1
        $name = $c.Name
        $dll = $c.Dll
        Remove-Item -LiteralPath generated.cpp -ErrorAction SilentlyContinue
        & $tool generated.cpp $id managed all Unrelated.Exercises $name 'i32(i32)' $dll --framework @framework
        if ($LASTEXITCODE) { throw "ncr_aot failed for $name" }
        & cl.exe @flags @private /I "$repo/src" borrows_mixed.cpp "/Fo:$name.obj"
        if ($LASTEXITCODE) { throw "Failed to compile borrows_mixed for $name" }
        & link.exe /nologo "/out:$name.exe" "$name.obj" $lib bcrypt.lib
        if ($LASTEXITCODE) { throw "Failed to link borrows_mixed for $name" }
        & "./$name.exe" $dll --framework @framework --method Unrelated.Exercises $name --tamper @($c.Runs) |
            Tee-Object -FilePath "$name.log" | Out-Host
        if ($LASTEXITCODE) { throw "TASK-078 AOT/mixed parity or tamper check failed for $name" }
    }

    # 3. Public C11 host seal_static verification on AddressOrder (normal + caught NRE)
    #    and stripped-trailer rejection through the versioned C ABI.
    $hostC = @'
#include <novaclr/api.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static NCR_Bytes cbytes(const char* text) {
    const NCR_Bytes result = {(const uint8_t*)text, (uint32_t)strlen(text)};
    return result;
}

static NCR_Handle load_file(const NCR_ApiR6* api, NCR_Handle ctx, const char* path, int framework) {
    FILE* f = NULL;
    if (fopen_s(&f, path, "rb") != 0 || fseek(f, 0, SEEK_END) != 0) exit(2);
    long n = ftell(f);
    if (n <= 0 || fseek(f, 0, SEEK_SET) != 0) exit(2);
    uint8_t* buf = (uint8_t*)malloc((size_t)n);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) exit(2);
    fclose(f);
    NCR_Handle img = 0;
    const NCR_Bytes input = {buf, (uint32_t)n};
    const NCR_Status st = framework ? api->base.load_framework(ctx, input, &img)
                                    : api->base.base.load(ctx, input, &img);
    free(buf);
    if (st != NCR_OK || !img) exit(3);
    return img;
}

int main(int argc, char** argv) {
    if (argc != 5) return 2;
    const char* dll = argv[1];
    const int expected_seal = atoi(argv[2]);
    const int32_t arg0 = (int32_t)atoi(argv[3]);
    const int32_t exp0 = (int32_t)atoi(argv[4]);
    const NCR_Api* table = NULL;
    if (ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR6), &table) != NCR_OK || !table) return 4;
    const NCR_ApiR6* api = (const NCR_ApiR6*)table;
    const NCR_ApiR1* common = &api->base.base;
    NCR_Handle ctx = 0;
    if (common->base.create(&ctx) != NCR_OK) return 5;
    const NCR_Handle main_img = load_file(api, ctx, dll, 0);
    load_file(api, ctx, "System.Private.CoreLib.dll", 1);
    load_file(api, ctx, "System.Runtime.dll", 1);
    load_file(api, ctx, "System.Collections.dll", 1);
    const NCR_Status seal = api->seal_static(ctx, 201u);
    if ((int)seal != expected_seal) {
        fprintf(stderr, "seal_static status=%d expected=%d\n", (int)seal, expected_seal);
        return 10;
    }
    if (seal == NCR_OK) {
        NCR_Handle m = 0;
        if (common->resolve(ctx, main_img, cbytes("Unrelated.Exercises"),
                            cbytes("AddressOrder"), cbytes("i32(i32)"), &m) != NCR_OK) return 11;
        int32_t input = arg0, res = INT32_MIN;
        if (common->invoke_i32(ctx, m, &input, 1, &res) != NCR_OK || res != exp0) return 12;
        input = 13;
        res = INT32_MIN;
        if (common->invoke_i32(ctx, m, &input, 1, &res) != NCR_OK || res != 0) return 13;
    } else {
        NCR_FailureInfo failure;
        uint32_t needed = 0;
        if (common->failure_info(NCR_FAILURE_VERSION, &failure, sizeof(failure), &needed) != NCR_OK) return 14;
        if ((int)failure.status != expected_seal || failure.stage != NCR_STAGE_SEAL ||
            failure.steps != 0 || failure.effects != 0) return 15;
    }
    if (common->base.close(ctx) != NCR_OK) return 16;
    return 0;
}
'@
    Set-Content -LiteralPath borrows_host.c -Value $hostC -Encoding utf8NoBOM
    & cl.exe @flags /std:c11 /TC /c /I "$prefix/include" borrows_host.c
    if ($LASTEXITCODE) { throw 'Failed to compile C11 borrows_host.c' }
    Remove-Item -LiteralPath generated.cpp -ErrorAction SilentlyContinue
    & $tool generated.cpp 201 managed all Unrelated.Exercises AddressOrder 'i32(i32)' NullableBorrows.dll --framework @framework
    if ($LASTEXITCODE) { throw 'ncr_aot failed for C11 AddressOrder' }
    & cl.exe @flags @private generated.cpp /Fo:c11_address_order.obj
    if ($LASTEXITCODE) { throw 'Failed to compile generated AddressOrder provider' }
    & link.exe /nologo /out:c11_address_order.exe borrows_host.obj c11_address_order.obj $lib bcrypt.lib
    if ($LASTEXITCODE) { throw 'Failed to link C11 AddressOrder host' }
    & ./c11_address_order.exe NullableBorrows.dll 0 0 11
    if ($LASTEXITCODE) { throw 'C11 seal_static AddressOrder execution failed' }

    # Strip NCB1 trailer via wrapper and confirm public C ABI seal_static rejects with NCR_BAD_IMAGE (5).
    $stripCpp = @'
#define linked_package test_generated_package
#include "generated.cpp"
#undef linked_package
namespace novaclr::aot {
const StaticPackage* linked_package() noexcept {
    static StaticPackage copy;
    const auto& orig = *test_generated_package();
    copy = orig;
    for (std::uint32_t i = 0; i + 2 <= orig.word_count; ++i) {
        if (orig.words[i] == 0x4e434231u && i + 2 + orig.words[i + 1] == orig.word_count) {
            copy.word_count = i;
            return &copy;
        }
    }
    return nullptr;
}
}
'@
    Set-Content -LiteralPath strip_ncb1.cpp -Value $stripCpp -Encoding utf8NoBOM
    & cl.exe @flags @private strip_ncb1.cpp /Fo:strip_ncb1.obj
    if ($LASTEXITCODE) { throw 'Failed to compile stripped NCB1 wrapper' }
    & link.exe /nologo /out:c11_stripped.exe borrows_host.obj strip_ncb1.obj $lib bcrypt.lib
    if ($LASTEXITCODE) { throw 'Failed to link C11 stripped NCB1 host' }
    & ./c11_stripped.exe NullableBorrows.dll 5 0 11
    if ($LASTEXITCODE) { throw 'C11 seal_static did not reject stripped NCB1 package with BAD_IMAGE' }
    Write-Host 'C11 public seal_static AddressOrder + stripped-NCB1 rejection passed'
} finally {
    Pop-Location
}
