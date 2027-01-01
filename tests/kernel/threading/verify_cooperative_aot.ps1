#requires -Version 7.0
# Run from an x64 MSVC shell. BuildDir is the single-configuration Ninja
# tree built with NOVACLR_BUILD_AOT_TOOL=ON from the same source revision.
param(
    [Parameter(Mandatory)][string]$BuildDir,
    [Parameter(Mandatory)][string]$Cases,
    [Parameter(Mandatory)][string]$Framework,
    [ValidateSet('Debug', 'Release')][string]$Config = 'Debug',
    [string]$SourceDir = "$PSScriptRoot/../../..",
    [string]$Dotnet = '',
    [string]$OutDir = (Join-Path ([IO.Path]::GetTempPath()) ("nova-gc-aot-" + [guid]::NewGuid()))
)
$ErrorActionPreference = 'Stop'
$source = (Get-Item -LiteralPath $SourceDir).FullName
$builder = (Get-Item -LiteralPath "$BuildDir/ncr_aot.exe").FullName
$library = (Get-Item -LiteralPath "$BuildDir/novaclr.lib").FullName
$image = (Get-Item -LiteralPath $Cases).FullName
$runtime = (Get-Item -LiteralPath $Framework).FullName
$test = (Get-Item -LiteralPath "$PSScriptRoot/cooperative_managed_test.cpp").FullName
if (Test-Path -LiteralPath $OutDir) { throw 'Use a new output directory' }
$work = (New-Item -ItemType Directory -Path $OutDir).FullName
$flags = @('/nologo','/std:c++17','/W4','/WX','/EHsc','/utf-8','/I',"$source/src")
if ($Config -eq 'Debug') { $flags += '/MDd','/D_ITERATOR_DEBUG_LEVEL=0','/Od','/RTC1' }
else { $flags += '/MD','/O2','/DNDEBUG' }
$inputs = @('Nova.Tests.KernelCases','Interior','i32(i32)',$image,'--framework',
            "$runtime/System.Private.CoreLib.dll", "$runtime/System.Runtime.dll",
            "$runtime/System.Collections.dll")
Write-Output "Cooperative AOT evidence $work"

function Resolve-DotnetExe([string]$explicit, [string]$fxPath) {
    if ($explicit) { return (Get-Item -LiteralPath $explicit).FullName }
    $cur = $fxPath
    for ($i = 0; $i -lt 5; $i++) {
        $cand = Join-Path $cur 'dotnet.exe'
        if (Test-Path -LiteralPath $cand) { return (Get-Item -LiteralPath $cand).FullName }
        $parent = Split-Path -Parent $cur
        if (-not $parent -or $parent -eq $cur) { break }
        $cur = $parent
    }
    if ($env:DOTNET_ROOT) {
        $cand = Join-Path $env:DOTNET_ROOT 'dotnet.exe'
        if (Test-Path -LiteralPath $cand) { return (Get-Item -LiteralPath $cand).FullName }
    }
    $cmd = Get-Command dotnet -ErrorAction Stop
    return $cmd.Source
}

$dotnetExe = Resolve-DotnetExe $Dotnet $runtime
$dotnetRoot = Split-Path -Parent $dotnetExe
$cscDll = Join-Path $dotnetRoot 'sdk/10.0.403/Roslyn/bincore/csc.dll'
$refDir = Join-Path $dotnetRoot 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0'
if (-not (Test-Path -LiteralPath $cscDll)) { throw "Missing Roslyn csc.dll at $cscDll" }
if (-not (Test-Path -LiteralPath $refDir)) { throw "Missing net10.0 ref pack at $refDir" }

$simdCs = @'
using System;
using System.Numerics;
using System.Runtime.CompilerServices;
using System.Runtime.Intrinsics;

namespace SimdCoopFixture;

public sealed class Cell
{
    public int Value;
    public Cell(int value) => Value = value;
}

public static class Cases
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Mix(int h, int v) => unchecked((h ^ v) * 16777619);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int MixFloat(int h, float v) => Mix(h, BitConverter.SingleToInt32Bits(v));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int MixDouble(int h, double v)
    {
        long bits = BitConverter.DoubleToInt64Bits(v);
        h = Mix(h, unchecked((int)bits));
        return Mix(h, unchecked((int)((ulong)bits >> 32)));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int StepInt(Cell[] cells, Vector128<int> vi, int seed)
    {
        // Allocate and overwrite a heap reference, then collect cooperatively
        // while Vector128<int>/Vector64<int> values live on active frames.
        var fresh = new Cell(seed + 19);
        cells[0] = fresh;
        GC.Collect();

        var vi2 = Vector128.Add(vi, Vector128.Create(1, 2, 3, 4));
        var lo = Vector64.BitwiseAnd(vi2.GetLower(), Vector64.Create(0x7fff, 0x7fff));
        var hi = Vector64.BitwiseOr(vi2.GetUpper(), Vector64.Create(0x101, 0x202));
        var xr = Vector64.Xor(lo, ~hi);
        var vi3 = vi2.WithLower(xr).WithElement(3, vi2.GetElement(3) ^ seed);

        int h = unchecked((int)2166136261U);
        h = Mix(h, cells[0].Value);
        h = Mix(h, vi3.GetElement(0));
        h = Mix(h, vi3.GetElement(1));
        h = Mix(h, vi3.GetElement(2));
        h = Mix(h, vi3.GetElement(3));
        return h;
    }

    public static int SimdCoopInt(int seed)
    {
        var cells = new Cell[1];
        cells[0] = new Cell(seed);
        var vi = Vector128.Create(seed, seed * 3 + 1, seed ^ 0x55, -seed);
        return StepInt(cells, vi, seed);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int StepFloat(int seed)
    {
        var cells = new Cell[1];
        cells[0] = new Cell(seed);
        var vi = Vector128.Create(seed, seed * 3 + 1, seed ^ 0x55, -seed);
        var v4 = new Vector4(1.25f, -2.5f, 3.75f, 0.5f);
        var m = Matrix4x4.CreateTranslation(2.0f, -1.5f, 4.25f);

        // Allocate and overwrite a heap reference, then collect cooperatively
        // while Vector128/Vector4/Matrix4x4 values live on active frames.
        var fresh = new Cell(seed + 19);
        cells[0] = fresh;
        GC.Collect();

        var m2 = Matrix4x4.Transpose(m * Matrix4x4.CreateScale(1.5f, 2.0f, 0.5f));
        var t = Vector4.Transform(v4, m2);
        var q = Quaternion.Multiply(
            new Quaternion(0.25f, -0.5f, 0.75f, 1.0f),
            new Quaternion(-0.125f, 0.375f, -0.25f, 0.875f));

        // Exact FMA cancellations sensitive to host MXCSR (DAZ/FTZ/RZ 0xdfc0).
        float f32a = BitConverter.Int32BitsToSingle(0x3f800001);
        float f32c = BitConverter.Int32BitsToSingle(unchecked((int)0xbf800002));
        float fma32 = float.MultiplyAddEstimate(f32a, f32a, f32c);
        double f64a = BitConverter.Int64BitsToDouble(0x3ff0000000000001L);
        double f64c = BitConverter.Int64BitsToDouble(unchecked((long)0xbff0000000000002UL));
        double fma64 = double.MultiplyAddEstimate(f64a, f64a, f64c);

        var vi2 = Vector128.Add(vi, Vector128.Create(1, 2, 3, 4));
        var lo = Vector64.BitwiseAnd(vi2.GetLower(), Vector64.Create(0x7fff, 0x7fff));
        var vi3 = vi2.WithLower(lo);

        int h = unchecked((int)2166136261U);
        h = Mix(h, cells[0].Value);
        h = Mix(h, vi3.GetElement(0));
        h = Mix(h, vi3.GetElement(1));
        h = Mix(h, vi3.GetElement(2));
        h = Mix(h, vi3.GetElement(3));
        h = MixFloat(h, t.X);
        h = MixFloat(h, t.Y);
        h = MixFloat(h, t.Z);
        h = MixFloat(h, t.W);
        h = MixFloat(h, q.X);
        h = MixFloat(h, q.Y);
        h = MixFloat(h, q.Z);
        h = MixFloat(h, q.W);
        h = MixFloat(h, fma32);
        h = MixDouble(h, fma64);
        return h;
    }

    public static int SimdCoopFloat(int seed)
    {
        return StepFloat(seed);
    }

    public static void Main()
    {
        Console.WriteLine($"ORACLE_INT 7 {SimdCoopInt(7)}");
        Console.WriteLine($"ORACLE_INT -13 {SimdCoopInt(-13)}");
        Console.WriteLine($"ORACLE_INT 37 {SimdCoopInt(37)}");
        Console.WriteLine($"ORACLE_FLT 7 {SimdCoopFloat(7)}");
        Console.WriteLine($"ORACLE_FLT -13 {SimdCoopFloat(-13)}");
        Console.WriteLine($"ORACLE_FLT 37 {SimdCoopFloat(37)}");
    }
}
'@

$simdCpp = @'
#include "aot/static_package.h"
#include "bcl/net10/service_catalog.h"
#include "loader/framework_input.h"
#include "prepare/managed_plan.h"
#include "runtime/cooperative_driver.h"
#include "runtime/static_binding.h"
#include "vm/managed_heap.h"
#include "vm/static_state.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <string_view>
#include <vector>
#include <xmmintrin.h>

namespace {

using namespace novaclr;
using namespace novaclr::threading;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "cooperative SIMD AOT assertion at line %d\n", line);
        std::exit(1);
    }
}

#define CHECK(cond) check((cond), __LINE__)

struct Input {
    std::vector<std::uint8_t> bytes;
    explicit Input(const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const std::streamoff size = file.tellg();
        CHECK(size > 0 && size <= UINT32_MAX);
        bytes.resize(static_cast<std::size_t>(size));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(bytes.data()), size);
        CHECK(file.good());
    }
    Bytes view() const { return {bytes.data(), static_cast<std::uint32_t>(bytes.size())}; }
};

enum class Strategy { Full, Incremental, Fallback };

struct Barrier {
    runtime::CooperativeDriver& driver;
    const runtime::CallProgram& program;
    Strategy strategy;
    std::promise<void> allocation;
    std::promise<void> reached;
    bool started = false;
    bool issued = false;

    static void observe(const runtime::SuspendedCall& call, void* state) noexcept {
        auto& self = *static_cast<Barrier*>(state);
        CHECK(call.managed && call.stack);
        if (self.issued) return;
        const auto& method = self.program.method(call.method);
        for (const auto& site : method.code.sites) {
            if (site.il_offset != call.il_offset) continue;
            if (site.op == ir::ManagedOp::NewObject && self.strategy != Strategy::Full && !self.started) {
                self.started = true;
                self.allocation.set_value();
            } else if (site.binding.service == static_cast<std::uint32_t>(bcl::net10::Service::Collect)) {
                self.issued = true;
                self.reached.set_value();
            } else {
                continue;
            }
            const auto end = Clock::now() + 10s;
            while (self.driver.gate().progress().phase != PausePhase::Gathering) {
                CHECK(Clock::now() < end);
                std::this_thread::yield();
            }
            return;
        }
    }
};

void run_case(const std::filesystem::path& fixture_path, const std::filesystem::path& fx_dir,
              std::string_view entry_name, std::uint32_t package_id,
              std::string_view selection, Strategy strategy, std::int32_t seed,
              std::int32_t expected, bool stress) {
    using loader::FrameworkInput;
    const metadata::CliImage fixture(Input(fixture_path).view());
    const FrameworkInput core(Input(fx_dir / "System.Private.CoreLib.dll").view(), "win-x64");
    const FrameworkInput system(Input(fx_dir / "System.Runtime.dll").view(), "win-x64");
    const FrameworkInput collections(Input(fx_dir / "System.Collections.dll").view(), "win-x64");
    const FrameworkInput vectors(Input(fx_dir / "System.Numerics.Vectors.dll").view(), "win-x64");
    const FrameworkInput intrinsics(Input(fx_dir / "System.Runtime.Intrinsics.dll").view(), "win-x64");
    const types::BindingScope scope(
        {&fixture, &core.image(), &system.image(), &collections.image(), &vectors.image(), &intrinsics.image()},
        {&core, &system, &collections, &vectors, &intrinsics});
    types::InstantiationTable table(scope);
    types::LayoutTable layouts(table);
    vm::StaticState state;
    vm::ManagedHeap heap(table, layouts);
    runtime::ManagedServices services{table, layouts, heap};
    services.collect_at_stops = stress;

    const auto token = fixture.resolve_i32("SimdCoopFixture.Cases", entry_name, "i32(i32)");
    const auto program = runtime::bind_static(table, state, package_id);
    const auto* package = aot::linked_package();
    CHECK(package && package->token == token);
    CHECK((selection == "all" && package->selection == aot::Selection::All) ||
          (selection == "root" && package->selection == aot::Selection::Root) ||
          (selection == "callees" && package->selection == aot::Selection::Callees));

    runtime::CooperativeDriver driver(1019, 2, state, &services);
    const bool incremental = strategy != Strategy::Full;
    if (incremental) {
        heap.heap().prepare_incremental(strategy == Strategy::Incremental ? 4096 : 0);
    }
    Barrier barrier{driver, program, strategy, {}, {}};
    driver.observe(Barrier::observe, &barrier);

    const auto input = driver.submit(21, program, 200000);
    auto& queue = driver.completions();
    {
        auto origin = queue.enter(input);
        CHECK(origin && origin.complete(seed));
    }

    auto allocation = barrier.allocation.get_future();
    auto reached = barrier.reached.get_future();
    gc::CollectionStats stats{};
    auto collector = std::async(std::launch::async, [&] {
        if (incremental) {
            CHECK(allocation.wait_for(10s) == std::future_status::ready);
            gc::CollectionStats initial{};
            CHECK(driver.collect_for(10s, initial, gc::CollectionPhase::Begin, 1));
            CHECK(!initial.objects_freed);
        }
        CHECK(reached.wait_for(10s) == std::future_status::ready);
        const auto phase = incremental ? gc::CollectionPhase::Finish : gc::CollectionPhase::Full;
        CHECK(driver.collect_for(10s, stats, phase));
        CHECK(stats.fell_back == (strategy == Strategy::Fallback));
        CHECK(stats.objects_marked >= 2);
    });

    // Set hostile host MXCSR (0xdfc0 = RZ + DAZ + FTZ + all exceptions masked)
    // across the entire cooperative AOT SIMD invocation and verify exact preservation!
    const unsigned saved_csr = _mm_getcsr();
    _mm_setcsr(0xdfc0u);
    runtime::Delivery out{};
    PumpResult pump = PumpResult::Pending;
    unsigned after_csr = 0;
    try {
        pump = driver.advance(Clock::now() + 10s, out);
        after_csr = _mm_getcsr();
    } catch (...) {
        _mm_setcsr(saved_csr);
        throw;
    }
    _mm_setcsr(saved_csr);

    collector.get();
    CHECK(pump == PumpResult::Work);
    CHECK((after_csr & 0xffc0u) == 0xdfc0u);
    CHECK(!out.status.faulted && out.result == expected);
    CHECK(out.status.collection_calls == 1);
    CHECK(out.status.compiled_entries > 0);
    CHECK((out.status.interpreted_entries != 0) == (selection != "all"));
    if (stress) {
        CHECK(out.status.stress_collections > 0);
    }
    CHECK(!heap.heap().incremental_active());
    std::printf("%.*s(%d) sel=%.*s strat=%d stress=%d result=%d compiled=%llu interpreted=%llu "
                "steps=%llu marked=%llu mxcsr=0x%04x\n",
                static_cast<int>(entry_name.size()), entry_name.data(), seed,
                static_cast<int>(selection.size()), selection.data(),
                static_cast<int>(strategy), stress ? 1 : 0, out.result.value(),
                static_cast<unsigned long long>(out.status.compiled_entries),
                static_cast<unsigned long long>(out.status.interpreted_entries),
                static_cast<unsigned long long>(out.steps),
                static_cast<unsigned long long>(stats.objects_marked),
                after_csr & 0xffc0u);

    driver.request_close();
    CHECK(queue.confirm_stopped(input));
    CHECK(driver.advance(Clock::now() + 10s, out) == PumpResult::Work);
    CHECK(out.action == CompletionAction::Release);
    CompletionReport final{};
    CHECK(driver.advance(Clock::now() + 10s, out, &final, sizeof(final)) == PumpResult::Closed);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 9);
    const std::filesystem::path fixture_path(argv[1]);
    const std::filesystem::path fx_dir(argv[2]);
    const std::string_view entry_name(argv[3]);
    const auto package_id = static_cast<std::uint32_t>(std::strtoul(argv[4], nullptr, 10));
    const std::string_view selection(argv[5]);
    const std::int32_t e7 = std::strtol(argv[6], nullptr, 10);
    const std::int32_t em13 = std::strtol(argv[7], nullptr, 10);
    const std::int32_t e37 = std::strtol(argv[8], nullptr, 10);
    run_case(fixture_path, fx_dir, entry_name, package_id, selection, Strategy::Full, 7, e7, false);
    run_case(fixture_path, fx_dir, entry_name, package_id, selection, Strategy::Incremental, -13, em13, false);
    run_case(fixture_path, fx_dir, entry_name, package_id, selection, Strategy::Fallback, 37, e37, false);
    run_case(fixture_path, fx_dir, entry_name, package_id, selection, Strategy::Full, 37, e37, true);
    std::printf("PASS cooperative SIMD AOT (%.*s/%.*s, MXCSR 0xdfc0 preserved)\n",
                static_cast<int>(entry_name.size()), entry_name.data(),
                static_cast<int>(selection.size()), selection.data());
    return 0;
}
'@

Push-Location -LiteralPath $work
try {
    & cl.exe @flags /c $test /Fo:main.obj
    if ($LASTEXITCODE) { throw 'Test compilation failed' }
    foreach ($selection in 'root','callees','all') {
        & $builder "$selection.cpp" 7011 managed $selection @inputs
        if ($LASTEXITCODE) { throw "Package generation failed for $selection" }
        & cl.exe @flags main.obj "$selection.cpp" $library bcrypt.lib "/Fe:$selection.exe"
        if ($LASTEXITCODE) { throw "Generated package link failed for $selection" }
        & "./$selection.exe" $image $runtime $selection | Tee-Object -FilePath "$selection.log"
        if ($LASTEXITCODE) { throw "Cooperative execution failed for $selection" }
    }

    # Stage 2: ADR-0033 pure-software SIMD + Matrix4x4 + Quaternion + FMA under
    # cooperative GC pause (Full/Incremental/Fallback + stress GC) & hostile MXCSR 0xdfc0.
    [System.IO.File]::WriteAllText((Join-Path $work 'SimdCoopCases.cs'), $simdCs, [System.Text.UTF8Encoding]::new($false))
    [System.IO.File]::WriteAllText((Join-Path $work 'simd_coop_main.cpp'), $simdCpp, [System.Text.UTF8Encoding]::new($false))
    $rtCfg = '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}'
    [System.IO.File]::WriteAllText((Join-Path $work 'SimdCoopCases.runtimeconfig.json'), "$rtCfg`n", [System.Text.UTF8Encoding]::new($false))

    & $dotnetExe $cscDll -nologo -noconfig -nostdlib+ -langversion:14 -target:exe -platform:anycpu `
        -deterministic+ -optimize+ -out:SimdCoopCases.dll `
        "-r:$refDir/System.Runtime.dll" "-r:$refDir/System.Console.dll" `
        "-r:$refDir/System.Numerics.Vectors.dll" "-r:$refDir/System.Runtime.Intrinsics.dll" `
        SimdCoopCases.cs
    if ($LASTEXITCODE) { throw 'SimdCoopCases.dll compilation failed' }

    $oracleOut = & $dotnetExe SimdCoopCases.dll
    if ($LASTEXITCODE) { throw 'SimdCoopCases.dll .NET 10.0.14 oracle execution failed' }
    $oracleInt = @{}
    $oracleFlt = @{}
    foreach ($line in $oracleOut) {
        Write-Output $line
        if ($line -match '^ORACLE_INT (-?\d+) (-?\d+)$') {
            $oracleInt[$Matches[1]] = $Matches[2]
        } elseif ($line -match '^ORACLE_FLT (-?\d+) (-?\d+)$') {
            $oracleFlt[$Matches[1]] = $Matches[2]
        }
    }
    foreach ($k in '7','-13','37') {
        if (-not ($oracleInt.ContainsKey($k) -and $oracleFlt.ContainsKey($k))) {
            throw "Unexpected SimdCoopCases oracle output: $($oracleOut -join ' | ')"
        }
    }

    & cl.exe @flags /c simd_coop_main.cpp /Fo:simd_main.obj
    if ($LASTEXITCODE) { throw 'simd_coop_main.cpp compilation failed' }

    $simdFixture = Join-Path $work 'SimdCoopCases.dll'
    $fwArgs = @('--framework',
                "$runtime/System.Private.CoreLib.dll", "$runtime/System.Runtime.dll",
                "$runtime/System.Collections.dll", "$runtime/System.Numerics.Vectors.dll",
                "$runtime/System.Runtime.Intrinsics.dll")

    # 2a. Integer Vector128<int>/Vector64<int> bitwise + lane + GC.Collect across root, callees, all.
    $simdIntInputs = @('SimdCoopFixture.Cases','SimdCoopInt','i32(i32)',$simdFixture) + $fwArgs
    foreach ($selection in 'root','callees','all') {
        & $builder "simd_int_$selection.cpp" 7019 managed $selection @simdIntInputs
        if ($LASTEXITCODE) { throw "SIMD Int AOT package generation failed for $selection" }
        & cl.exe @flags simd_main.obj "simd_int_$selection.cpp" $library bcrypt.lib "/Fe:simd_int_$selection.exe"
        if ($LASTEXITCODE) { throw "SIMD Int AOT package link failed for $selection" }
        & "./simd_int_$selection.exe" $simdFixture $runtime SimdCoopInt 7019 $selection `
            $oracleInt['7'] $oracleInt['-13'] $oracleInt['37'] |
            Tee-Object -FilePath "simd_int_$selection.log"
        if ($LASTEXITCODE) { throw "Cooperative SIMD Int AOT execution failed for $selection" }
    }

    # 2b. Mixed AOT root + interpreted Vector4/Matrix4x4/Quaternion/FMA/Vector128/GC.Collect
    #     under cooperative pauses (Full/Incremental/Fallback + stress GC) & hostile MXCSR 0xdfc0.
    $simdFltInputs = @('SimdCoopFixture.Cases','SimdCoopFloat','i32(i32)',$simdFixture) + $fwArgs
    & $builder 'simd_flt_root.cpp' 7023 managed root @simdFltInputs
    if ($LASTEXITCODE) { throw 'SIMD Float AOT package generation failed for root' }
    & cl.exe @flags simd_main.obj 'simd_flt_root.cpp' $library bcrypt.lib '/Fe:simd_flt_root.exe'
    if ($LASTEXITCODE) { throw 'SIMD Float AOT package link failed for root' }
    & './simd_flt_root.exe' $simdFixture $runtime SimdCoopFloat 7023 root `
        $oracleFlt['7'] $oracleFlt['-13'] $oracleFlt['37'] |
        Tee-Object -FilePath 'simd_flt_root.log'
    if ($LASTEXITCODE) { throw 'Cooperative SIMD Float AOT execution failed for root' }
} finally {
    Pop-Location
}
