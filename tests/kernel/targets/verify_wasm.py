"""R1/R2 Wasm32 experiment on Windows. First run tests/kernel/reference/verify.ps1.

python -B tests/kernel/targets/verify_wasm.py --packs <dotnet/packs> --out <new-dir>
    --cases <original/KernelCases.dll> --probe <Probe.dll> [--browser <chrome.exe>]

Python 3.11+, dotnet 10.0.403, CMake, Ninja, Node 22+ and Microsoft Emscripten
3.1.56 SDK, Python and Cache packs. No installation. Optional --generated
checks three standalone functions from tests/kernel/aot/verify.ps1 Generated.cpp,
without artifact registration or mixed managed calls. --aot-tool points to the
matching host SDK bin/ncr_aot executable and verifies an actual Wasm32 static
provider with a compiled Statics root and interpreted generic callees, plus the
expanded Wasm32 R6 matrix (Selection::Callees, Selection::All, cross-assembly
Calls.dll/Provider.dll, and extended proof/tamper/load-order negative controls). --r1-prefix optionally
replays the first Statics rejection in a separate Node process linked to the
prior single-kernel R1 installation. --negative-fx tests the R3 API's rejection
of the three Windows implementation assemblies. Never distribute the local
test payload. Exit 0 requires all selected checks to match. Inspect *.log on failure.
"""

import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
CASES = "8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3"
PROBE = "414730b3f91719f40df318ca80e2d18c9abe6a8e97d475e565a2ed1c68581c95"
WINDOWS = {
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Collections.dll": "78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d",
}


def executable(name):
    found = shutil.which(name)
    if not found:
        raise FileNotFoundError(name)
    return Path(found).resolve()


def digest(data):
    return hashlib.sha256(data).hexdigest()


def configure(packs, version, node, out):
    def tools(kind):
        return packs / f"Microsoft.NET.Runtime.Emscripten.3.1.56.{kind}.win-x64" / version / "tools"

    sdk = tools("Sdk")
    em = sdk / "emscripten"
    python = tools("Python") / "python.exe"
    cache = tools("Cache") / "emscripten/cache"
    for item in (python, em / "em++.py", cache / "sysroot", sdk / "bin/clang++.exe"):
        if not item.exists():
            raise FileNotFoundError(item)
    env = os.environ.copy()
    env.update(EM_CACHE=str(cache), EM_CONFIG=str(em / ".emscripten"),
               DOTNET_EMSCRIPTEN_LLVM_ROOT=str(sdk / "bin"),
               DOTNET_EMSCRIPTEN_BINARYEN_ROOT=str(sdk), DOTNET_EMSCRIPTEN_NODE_JS=str(node),
               EMSDK_PYTHON=str(python), PYTHONDONTWRITEBYTECODE="1",
               TEMP=str(out), TMP=str(out), DOTNET_CLI_TELEMETRY_OPTOUT="1",
               DOTNET_NOLOGO="1", DOTNET_CLI_HOME=str(out))
    return env, em, python


def verify_static_matrix(out, run, em, python, node, dotnet, csc, ref, browsers,
                         source_root, sdk, library, tool, private, cases_path, probe_path,
                         calls_path):
    """Verify Wasm32 R6 Callees, All, cross-assembly Calls.dll, and extended tamper controls."""
    matrix_dir = out / "static-matrix"
    matrix_dir.mkdir()
    calls_dir = source_root / "tests/kernel/calls"
    provider_dll = matrix_dir / "Provider.dll"
    run("matrix-provider", dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
        "-target:library", "-optimize+", "-deterministic+", "-warnaserror+",
        f"-r:{ref / 'System.Runtime.dll'}", f"-out:{provider_dll}", calls_dir / "Provider.cs")
    if calls_path is not None:
        calls_dll = calls_path.resolve()
    else:
        calls_dll = matrix_dir / "Calls.dll"
        run("matrix-calls", dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
            "-target:library", "-optimize+", "-deterministic+", "-warnaserror+",
            f"-r:{ref / 'System.Runtime.dll'}", f"-r:{provider_dll}", f"-out:{calls_dll}",
            calls_dir / "Calls.cs")

    wrapper_template = r"""
#define linked_package original_package
#include "GENERATED_FILE"
#undef linked_package

#include <novaclr/api.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace novaclr::aot {
namespace {

static_assert(sizeof(void*) == 4 && sizeof(MixedEntry) == 4);
static_assert(sizeof(Action) == 24 && sizeof(StaticPackage) == 48);

constexpr std::uint32_t kMaxSymbols = 8;
std::uint32_t slot_entries[kMaxSymbols]{};
std::uint32_t slot_resumes[kMaxSymbols]{};
std::uint32_t active_fault = 0;

template<std::uint32_t I>
Action observe_slot(std::uint64_t* slots, std::uint32_t count, std::uint32_t resume,
                    void* user, Charge charge) noexcept {
    const auto action = original_package()->symbols[I].entry(slots, count, resume, user, charge);
    if (resume) ++slot_resumes[I];
    else ++slot_entries[I];
    return action;
}

constexpr MixedEntry kTrampolines[kMaxSymbols] = {
    observe_slot<0>, observe_slot<1>, observe_slot<2>, observe_slot<3>,
    observe_slot<4>, observe_slot<5>, observe_slot<6>, observe_slot<7>,
};

}  // namespace

const StaticPackage* linked_package() noexcept {
    const auto& source = *original_package();
    if (source.target != 2u || source.managed != 0u ||
        source.selection != Selection::EXPECTED_SELECTION ||
        source.symbol_count < MIN_SYMBOLS || source.symbol_count > kMaxSymbols ||
        source.image_count != 2u || source.word_count < 4u ||
        source.words[source.word_count - 3] != 2u ||
        source.words[source.word_count - 2] != 32u ||
        source.words[source.word_count - 1] != 64u) {
        return nullptr;
    }
    static StaticPackage view;
    static StaticSymbol syms[kMaxSymbols];
    static std::vector<std::uint32_t> words_copy;
    view = source;
    words_copy.assign(source.words, source.words + source.word_count);
    for (std::uint32_t i = 0; i < source.symbol_count; ++i) {
        syms[i] = source.symbols[i];
        syms[i].entry = kTrampolines[i];
    }
    view.symbols = syms;
    view.words = words_copy.data();
    switch (active_fault) {
        case 1: view.target = 1u; break;
        case 2: view.word_count -= 3u; break;
        case 3: syms[0].entry = nullptr; break;
        case 4: view.protocol = 2u; break;
        case 5: view.managed = 1u; break;
        case 6: view.package_id = source.package_id + 1u; break;
        case 7: view.selection = static_cast<Selection>(99u); break;
        case 8: words_copy[source.word_count - 2] = 64u; break;
        case 9: words_copy[0] ^= 1u; break;
        default: break;
    }
    return &view;
}

}  // namespace novaclr::aot

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)
#define TEXT(s) (NCR_Bytes{reinterpret_cast<const std::uint8_t*>(s), sizeof(s) - 1})

static std::uint32_t total_entries() {
    std::uint32_t sum = 0;
    for (std::uint32_t i = 0; i < novaclr::aot::kMaxSymbols; ++i) sum += novaclr::aot::slot_entries[i];
    return sum;
}

static std::uint32_t total_resumes() {
    std::uint32_t sum = 0;
    for (std::uint32_t i = 0; i < novaclr::aot::kMaxSymbols; ++i) sum += novaclr::aot::slot_resumes[i];
    return sum;
}

static std::uint32_t distinct_entered() {
    std::uint32_t count = 0;
    for (std::uint32_t i = 0; i < novaclr::aot::kMaxSymbols; ++i) {
        if (novaclr::aot::slot_entries[i] > 0) ++count;
    }
    return count;
}

static int check_seal_failure(const NCR_ApiR6* r6, NCR_Handle ctx, std::uint32_t id,
                              NCR_Status expected) {
    const std::uint32_t before = total_entries();
    CHECK(r6->seal_static(ctx, id) == expected);
    NCR_FailureInfo info{};
    std::uint32_t needed = 0;
    CHECK(r6->base.base.failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &needed) == NCR_OK);
    CHECK(needed == sizeof(info) && info.status == expected && info.stage == NCR_STAGE_SEAL);
    CHECK(info.context == ctx && info.steps == 0 && info.effects == 0);
    CHECK(info.health == NCR_HEALTH_HEALTHY && info.disposition == NCR_DISPOSITION_CONTINUE);
    CHECK(total_entries() == before);
    return 0;
}

extern "C" int run_matrix(const std::uint8_t* a, std::uint32_t na,
                          const std::uint8_t* b, std::uint32_t nb,
                          std::uint32_t* stats_out) {
    const NCR_Api* base = nullptr;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR6), &base) == NCR_OK);
    CHECK(base && base->size >= sizeof(NCR_ApiR6));
    const auto* r6 = reinterpret_cast<const NCR_ApiR6*>(base);
    const auto* r1 = &r6->base.base;
    const std::uint32_t pkg_id = PACKAGE_ID;

    // 1. Missing dependency (single image) and reversed image load order must reject cleanly.
    {
        NCR_Handle ctx = 0, img0 = 0, img1 = 0;
        novaclr::aot::active_fault = 0;
        CHECK(base->create(&ctx) == NCR_OK);
        CHECK(r1->load(ctx, NCR_Bytes{a, na}, &img0) == NCR_OK);
        CHECK(check_seal_failure(r6, ctx, pkg_id, NCR_BAD_IMAGE) == 0);
        CHECK(base->close(ctx) == NCR_OK);

        CHECK(base->create(&ctx) == NCR_OK);
        CHECK(r1->load(ctx, NCR_Bytes{b, nb}, &img0) == NCR_OK);
        CHECK(r1->load(ctx, NCR_Bytes{a, na}, &img1) == NCR_OK);
        CHECK(check_seal_failure(r6, ctx, pkg_id, NCR_BAD_IMAGE) == 0);
        CHECK(base->close(ctx) == NCR_OK);
    }

    // 2. All 9 package/proof/trailer tamper faults must reject with 0 steps/0 effects
    //    and leave the open catalog healthy so fault=0 subsequently seals cleanly.
    const NCR_Status fault_expected[] = {
        NCR_OK,
        NCR_UNSUPPORTED,        // 1: win-x64 target header
        NCR_BAD_IMAGE,          // 2: stripped wasm32 trailer
        NCR_RESOLUTION_FAILED,  // 3: null symbol entry
        NCR_UNSUPPORTED,        // 4: wrong protocol
        NCR_UNSUPPORTED,        // 5: managed flag on wasm32
        NCR_UNSUPPORTED,        // 6: package_id mismatch
        NCR_UNSUPPORTED,        // 7: invalid selection enum
        NCR_BAD_IMAGE,          // 8: mutated wasm32 trailer pointer bits
        NCR_BAD_IMAGE,          // 9: mutated proof body word
    };

    const auto run_catalog = [&](int run_tampers) -> int {
        NCR_Handle ctx = 0, img_a = 0, img_b = 0;
        CHECK(base->create(&ctx) == NCR_OK);
        CHECK(r1->load(ctx, NCR_Bytes{a, na}, &img_a) == NCR_OK);
        CHECK(r1->load(ctx, NCR_Bytes{b, nb}, &img_b) == NCR_OK);
        if (run_tampers) {
            CHECK(check_seal_failure(r6, ctx, pkg_id + 55u, NCR_UNSUPPORTED) == 0);
            for (std::uint32_t f = 1; f <= 9; ++f) {
                novaclr::aot::active_fault = f;
                const int rc = check_seal_failure(r6, ctx, pkg_id, fault_expected[f]);
                if (rc) return rc;
            }
        }
        novaclr::aot::active_fault = 0;
        CHECK(r6->seal_static(ctx, pkg_id) == NCR_OK);
        CHECK(r1->seal(ctx) == NCR_WRONG_STATE);
        CHECK(r6->seal_static(ctx, pkg_id) == NCR_WRONG_STATE);

#if MATRIX_MODE == 1
        NCR_Handle statics = 0;
        CHECK(r1->resolve(ctx, img_a, TEXT("Nova.Tests.KernelCases"), TEXT("Statics"),
                          TEXT("i32(i32)"), &statics) == NCR_OK);
        const std::int32_t zero = 0;
        std::int32_t v0 = 0, v1 = 0;
        CHECK(r1->invoke_i32(ctx, statics, &zero, 1, &v0) == NCR_OK && v0 == 112);
        if (run_tampers) {
            CHECK(r1->invoke_i32(ctx, statics, &zero, 1, &v1) == NCR_OK && v1 == 324);
        }
#else
        NCR_Handle writes = 0, pending = 0;
        CHECK(r1->resolve(ctx, img_a, TEXT("Sample.Calls"), TEXT("Writes"),
                          TEXT("i32(i32)"), &writes) == NCR_OK);
        CHECK(r1->resolve(ctx, img_a, TEXT("Sample.Calls"), TEXT("Pending"),
                          TEXT("i32(i32)"), &pending) == NCR_OK);
        const std::int32_t zero = 0, seven = 7, neg1 = -1;
        std::int32_t out = 0;
        CHECK(r1->invoke_i32(ctx, writes, &zero, 1, &out) == NCR_OK && out == 0);
        CHECK(r1->invoke_i32(ctx, pending, &seven, 1, &out) == NCR_OK && out == 22);
        CHECK(r1->invoke_i32(ctx, writes, &zero, 1, &out) == NCR_OK && out == 1);
        CHECK(r1->invoke_i32(ctx, pending, &neg1, 1, &out) == NCR_OK && out == -2);
        CHECK(r1->invoke_i32(ctx, writes, &zero, 1, &out) == NCR_OK && out == 2);
#endif
        CHECK(base->close(ctx) == NCR_OK);
        return 0;
    };

    int rc = run_catalog(1);
    if (rc) return rc;
    rc = run_catalog(0);
    if (rc) return rc;

    const auto& src = *novaclr::aot::original_package();
    CHECK(distinct_entered() == src.symbol_count);
    CHECK(total_entries() >= src.symbol_count);
    if (stats_out) {
        stats_out[0] = src.symbol_count;
        stats_out[1] = distinct_entered();
        stats_out[2] = total_entries();
        stats_out[3] = total_resumes();
    }
    return 0;
}
"""

    cases = [
        ("callees", 82, "callees", "Callees", 2, 1,
         ["Nova.Tests.KernelCases", "Statics", "i32(i32)"], cases_path.resolve(), probe_path.resolve()),
        ("all", 83, "all", "All", 3, 1,
         ["Nova.Tests.KernelCases", "Statics", "i32(i32)"], cases_path.resolve(), probe_path.resolve()),
        ("calls-all", 84, "all", "All", 3, 2,
         ["Sample.Calls", "Pending", "i32(i32)"], calls_dll, provider_dll),
    ]

    matrix_summary = {}
    for label, pkg_id, sel_name, sel_enum, min_syms, mode, entry, dll_a, dll_b in cases:
        gen_cpp = matrix_dir / f"generated-{label}.cpp"
        run(f"matrix-gen-{label}", tool, "--target", "wasm32", gen_cpp, str(pkg_id),
            "scalar", sel_name, *entry, dll_a, dll_b)
        wrap_cpp = matrix_dir / f"wrap-{label}.cpp"
        wrap_src = (wrapper_template
                    .replace("GENERATED_FILE", gen_cpp.name)
                    .replace("EXPECTED_SELECTION", str(sel_enum))
                    .replace("MIN_SYMBOLS", str(min_syms))
                    .replace("PACKAGE_ID", f"{pkg_id}u")
                    .replace("MATRIX_MODE", str(mode)))
        wrap_cpp.write_text(wrap_src, encoding="utf-8")
        obj = matrix_dir / f"wrap-{label}.o"
        js = matrix_dir / f"matrix-{label}.js"
        wasm_path = matrix_dir / f"matrix-{label}.wasm"
        run(f"matrix-compile-{label}", python, "-B", em / "em++.py", "-std=c++17",
            "-fwasm-exceptions", "-O1", "-Wall", "-Wextra", "-Werror",
            "-I", sdk / "include", "-I", private, "-I", matrix_dir,
            "-c", wrap_cpp, "-o", obj)
        run(f"matrix-link-{label}", python, "-B", em / "em++.py", "-O1", "-std=c++17",
            "-fwasm-exceptions", "--no-entry", "-sMODULARIZE=1", "-sEXPORT_NAME=createMatrix",
            "-sALLOW_MEMORY_GROWTH=1",
            "-sEXPORTED_FUNCTIONS=_run_matrix,_malloc,_free",
            obj, library, "-o", js)
        wasm_bytes = wasm_path.read_bytes()
        bytes_a = dll_a.read_bytes()
        bytes_b = dll_b.read_bytes()
        script = (
            "const b64 = s => Uint8Array.from(atob(s), c => c.charCodeAt(0));\n"
            "async function runMatrix(factory) {\n"
            f"  const m = await factory({{wasmBinary: b64('{base64.b64encode(wasm_bytes).decode('ascii')}')}});\n"
            f"  const a = b64('{base64.b64encode(bytes_a).decode('ascii')}');\n"
            f"  const b = b64('{base64.b64encode(bytes_b).decode('ascii')}');\n"
            "  const pa = m._malloc(a.length), pb = m._malloc(b.length), ps = m._malloc(16);\n"
            "  if (!pa || !pb || !ps) throw new Error('allocation failed');\n"
            "  try {\n"
            "    m.HEAPU8.set(a, pa); m.HEAPU8.set(b, pb);\n"
            "    const rc = m._run_matrix(pa, a.length, pb, b.length, ps);\n"
            f"    if (rc) throw new Error('matrix {label} failed at line ' + rc);\n"
            "    const s = Array.from(m.HEAPU32.slice(ps / 4, ps / 4 + 4));\n"
            f"    return 'PASS wasm32-aot {label} symbols=' + s[0] + ' entered=' + s[1]"
            " + ' entries=' + s[2] + ' resumes=' + s[3] + ' tampers=11';\n"
            "  } finally {\n"
            "    m._free(pa); m._free(pb); m._free(ps);\n"
            "  }\n"
            "}\n"
        )
        cjs = matrix_dir / f"matrix-{label}.cjs"
        cjs.write_text(
            script + f"runMatrix(require('./{js.name}')).then(console.log).catch(e => {{"
            "console.error(e); process.exitCode = 1;});\n", encoding="utf-8")
        node_result = run(f"matrix-node-{label}", node, cjs)
        if not node_result.startswith(f"PASS wasm32-aot {label} "):
            raise RuntimeError(f"Unexpected matrix Node output for {label}: {node_result}")
        print(f"AOT matrix ({label}) Node: {node_result}", flush=True)
        browser_hits = []
        if browsers:
            html = matrix_dir / f"matrix-{label}.html"
            html.write_text(
                f'<!doctype html><body>pending<script src="{js.name}"></script><script>\n'
                + script
                + "runMatrix(createMatrix).then(r => { document.body.textContent = r; }, "
                "e => { document.body.textContent = 'FAIL ' + String(e); });</script></body>",
                encoding="utf-8")
            for i, browser in enumerate(browsers):
                dom = run(f"matrix-browser-{label}-{i}", executable(browser), "--headless",
                          "--no-first-run", "--disable-background-networking",
                          f"--user-data-dir={matrix_dir / f'prof-{label}-{i}'}",
                          "--virtual-time-budget=15000", "--dump-dom", html.as_uri())
                if f"<body>{node_result}</body>" not in dom:
                    raise RuntimeError(f"Browser mismatch for AOT matrix {label}")
                browser_hits.append(str(browser))
                print(f"AOT matrix ({label}) Browser: {node_result}", flush=True)
        matrix_summary[label] = {
            "package_id": pkg_id,
            "selection": sel_name,
            "result": node_result,
            "provider_sha256": digest(gen_cpp.read_bytes()),
            "wasm_sha256": digest(wasm_bytes),
            "inputs_sha256": {dll_a.name: digest(bytes_a), dll_b.name: digest(bytes_b)},
            "browsers": browser_hits,
        }
    return matrix_summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=ROOT)
    parser.add_argument("--prefix", type=Path,
                        help="Reuse an existing Wasm32 relocated SDK instead of rebuilding libnovaclr.a")
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--packs", required=True, type=Path)
    parser.add_argument("--pack-version", default="10.0.16")
    parser.add_argument("--cases", required=True, type=Path)
    parser.add_argument("--probe", required=True, type=Path)
    parser.add_argument("--calls", type=Path,
                        help="Optional prebuilt Calls.dll for Wasm32 cross-assembly static package test")
    parser.add_argument("--dotnet", default="dotnet")
    parser.add_argument("--node", default="node")
    parser.add_argument("--browser", action="append", default=[],
                        help="Chromium executable with headless --dump-dom, repeat per browser")
    parser.add_argument("--generated", type=Path, help="AOT experiment Generated.cpp")
    parser.add_argument("--aot-tool", type=Path, help="Installed native ncr_aot host executable")
    parser.add_argument("--r1-prefix", type=Path, help="Prior Wasm32 R1 installation for negative replay")
    parser.add_argument("--negative-fx", type=Path, help="10.0.14 win-x64 implementation directory")
    options = parser.parse_args()
    source_root = options.source.resolve()
    out = options.out.resolve()
    if out.is_relative_to(ROOT) or out.is_relative_to(source_root):
        parser.error("Use a new output directory outside the checkout")
    out.mkdir(parents=True, exist_ok=False)
    print(f"Wasm32 evidence in {out}", flush=True)
    node = executable(options.node)
    dotnet = executable(options.dotnet)
    env, em, python = configure(options.packs.resolve(), options.pack_version, node, out)

    def run(name, *args, expected_exit=0):
        with (out / f"{name}.log").open("wb") as log:
            result = subprocess.run(args, env=env, cwd=out, timeout=240, stdout=log,
                                    stderr=subprocess.STDOUT, check=False)
        output = (out / f"{name}.log").read_text(encoding="utf-8", errors="replace")
        if result.returncode != expected_exit:
            raise RuntimeError(f"{name} exited {result.returncode}\n{output[-3000:]}")
        return output.strip()

    inputs = {"backends": ["_run_inputs"]}
    hashes = {}

    def add_image(key, path, expected=None):
        data = path.read_bytes()
        hashes[key] = digest(data)
        if expected is not None and hashes[key] != expected:
            raise ValueError(f"{key} input differs from the reference fixture")
        inputs[key] = base64.b64encode(data).decode("ascii")

    add_image("cases", options.cases, CASES)
    add_image("probe", options.probe, PROBE)
    csc = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    ref = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    for arch in ("x64", "x86"):
        (out / arch).mkdir()
        image = out / arch / "KernelCases.dll"
        run(arch, dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
            "-target:library", "-optimize+", "-deterministic+", f"-platform:{arch}",
            f"-out:{image}", f"-r:{ref / 'System.Runtime.dll'}", f"-r:{ref / 'System.Collections.dll'}",
            source_root / "docs/examples/kernel/KernelCases.cs")
        add_image(arch, image)

    compiler = run("emcc", python, "-B", em / "emcc.py", "--version").splitlines()[0]
    node_version = run("node-version", node, "--version")
    if options.prefix:
        sdk = options.prefix.resolve()
        library = sdk / "lib/libnovaclr.a"
        hashes["library"] = digest(library.read_bytes())
        hashes["header"] = digest((sdk / "include/novaclr/api.h").read_bytes())
    else:
        run("configure", "cmake", "-S", source_root, "-B", "build", "-G", "Ninja",
            f"-DCMAKE_TOOLCHAIN_FILE={em / 'cmake/Modules/Platform/Emscripten.cmake'}",
            "-DBUILD_TESTING=OFF", "-DCMAKE_BUILD_TYPE=Release",
            "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON", f"-DCMAKE_INSTALL_PREFIX={out / 'stage'}")
        run("build", "cmake", "--build", "build", "--target", "install", "--parallel", "3", "--verbose")
        sdk = out / "relocated"
        (out / "stage").rename(sdk)
        library = sdk / "lib/libnovaclr.a"
        hashes["library"] = digest(library.read_bytes())
        hashes["header"] = digest((sdk / "include/novaclr/api.h").read_bytes())
        build = json.loads((out / "build/compile_commands.json").read_text(encoding="utf-8"))
        for command in build:
            source = Path(command["file"])
            if source.suffix == ".cpp" and "-fwasm-exceptions" not in command["command"]:
                raise ValueError(f"Missing target-side C++ exception handling in {source.name}")
            hashes[source.relative_to(source_root).as_posix()] = digest(source.read_bytes())
    for name in ("bridge.c", "consumer.c", "driver.js", "generated.c", "verify_wasm.py"):
        hashes[name] = digest((HERE / name).read_bytes())

    def compile_c(name, prefix=sdk, label=""):
        flags = ["-DNCR_TEST_STATIC"] if options.aot_tool and not label and name == "consumer" else []
        run(label + name, python, "-B", em / "emcc.py", "-std=c11", "-O1", "-Wall", "-Wextra",
            "-Werror", *flags, "-I", prefix / "include", "-c", HERE / (name + ".c"),
            "-o", label + name + ".o")

    compile_c("consumer")
    run("bridge", em.parent / "bin/clang.exe", "--target=wasm32", "-O1", "-nostdlib", "-std=c11",
        "-Wl,--no-entry", "-Wl,--export=dispatch", "-Wl,--allow-undefined", "-o", "bridge.wasm",
        HERE / "bridge.c")
    add_image("bridge", out / "bridge.wasm")
    driver = (HERE / "driver.js").read_text(encoding="utf-8")

    def link(stem, objects):
        exports = ["_malloc", "_free", "_reject_platform", "_load_inputs", "_run_statics",
                   *inputs["backends"]]
        if inputs.get("negativeFramework"):
            exports.append("_reject_framework")
        if inputs.get("staticPackage"):
            exports.extend(["_static_entries", "_static_resumes"])
        run(stem + "-link", python, "-B", em / "em++.py", "-O1", "-std=c++17", "-fwasm-exceptions",
            *objects, "-sMODULARIZE=1", "-sEXPORT_NAME=createRuntime", "-sALLOW_MEMORY_GROWTH=1",
            "-sEXPORTED_FUNCTIONS=" + ",".join(exports), "--no-entry", "-o", stem + ".js")
        wasm = (out / (stem + ".wasm")).read_bytes()
        hashes[stem + ".wasm"] = digest(wasm)
        hashes[stem + ".js"] = digest((out / (stem + ".js")).read_bytes())
        payload = json.dumps(dict(inputs, kernel=base64.b64encode(wasm).decode("ascii")))
        script = (driver + f'\nverify(require("./{stem}.js"), ' + payload
                  + ').then(console.log).catch(e => {console.error(e); process.exitCode = 1;});')
        (out / (stem + ".cjs")).write_text(script, encoding="utf-8")
        return payload

    if options.r1_prefix:
        prior = options.r1_prefix.resolve()
        hashes["priorHeader"] = digest((prior / "include/novaclr/api.h").read_bytes())
        compile_c("consumer", prior, "prior-")
        archive = prior / "lib/libnovaclr.a"
        hashes["priorLibrary"] = digest(archive.read_bytes())
        link("prior", ["prior-consumer.o", archive])
        failure = run("prior-node", node, "prior.cjs", expected_exit=1)
        first = "Statics status=8 stage=8 token=06000004 il=00000002 steps=0 effects=0 result=2147483647"
        if first not in failure.splitlines():
            raise RuntimeError(f"Unexpected R1 failure: {failure}")
        print("R1 replay", first, flush=True)

    objects = ["consumer.o", library]
    if options.aot_tool:
        tool = options.aot_tool.resolve()
        private = tool.parent.parent / "share/novaclr"
        for path in (tool, private / "aot/static_package.h", private / "aot/mixed.h",
                     HERE / "wasm_static.cpp"):
            hashes[path.name] = digest(path.read_bytes())
        for header in ("mixed.h", "static_package.h"):
            if hashes[header] != digest((source_root / "src/aot" / header).read_bytes()):
                raise ValueError(f"Host and target package headers differ: {header}")
        entry = ["root", "Nova.Tests.KernelCases", "Statics", "i32(i32)"]
        for arch in ("x86", "x64"):
            message = run("reject-" + arch, tool, "--target", "wasm32", "bad.cpp", "81",
                          "scalar", *entry, out / arch / "KernelCases.dll", expected_exit=1)
            if "Wasm32 requires an AnyCPU" not in message or (out / "bad.cpp").exists():
                raise RuntimeError(f"Failed to reject {arch} input: {message}")
        run("reject-managed", tool, "--target", "wasm32", "bad.cpp", "81", "managed", *entry,
            options.cases.resolve(), expected_exit=1)
        run("generate", tool, "--target", "wasm32", "generated.cpp", "81", "scalar", *entry,
            options.cases.resolve(), options.probe.resolve())
        hashes["provider"] = digest((out / "generated.cpp").read_bytes())
        run("compile-provider", python, "-B", em / "em++.py", "-std=c++17", "-fwasm-exceptions",
            "-O1", "-Wall", "-Wextra", "-Werror", "-I", private, "-I", out,
            "-c", HERE / "wasm_static.cpp", "-o", "provider.o")
        objects.insert(0, "provider.o")
        inputs["staticPackage"] = True
    if options.negative_fx:
        for name, expected in WINDOWS.items():
            add_image(name, options.negative_fx / name, expected)
        inputs["negativeFramework"] = list(WINDOWS)
        hashes["framework_target.c"] = digest((HERE / "framework_target.c").read_bytes())
        compile_c("framework_target")
        objects.insert(0, "framework_target.o")
    if options.generated:
        hashes["generated"] = digest(options.generated.read_bytes())
        compile_c("generated")
        objects.extend(["generated.o", options.generated.resolve()])
        inputs["backends"].append("_run_generated")
    payload = link("runtime", objects)
    result = run("node", node, "runtime.cjs")
    if not result.startswith("PASS wasm32 "):
        raise RuntimeError(f"Missing Node assertions: {result}")
    print(node_version, result, flush=True)
    browsers = []
    if options.browser:
        html = ('<!doctype html><body>pending<script src="runtime.js"></script><script>\n'
                + driver + '\nverify(createRuntime, ' + payload + ').then(result => {'
                'document.body.textContent = navigator.userAgent + " | " + result;'
                '}).catch(e => {document.body.textContent = String(e);});</script></body>')
        page = out / "run.html"
        page.write_text(html, encoding="utf-8")
        for i, browser in enumerate(options.browser):
            dom = run(f"browser{i}", executable(browser), "--headless", "--no-first-run",
                      "--disable-background-networking", f"--user-data-dir={out / f'profile{i}'}",
                      "--virtual-time-budget=15000", "--dump-dom", page.as_uri())
            match = re.search(r"<body>([^<]+) \| " + re.escape(result) + r"</body>", dom)
            if not match:
                raise RuntimeError(f"Browser did not match Node. Inspect {out / f'browser{i}.log'}")
            browsers.append(match.group(1))
            print(browsers[-1], result)
    summary = dict(target="wasm32", emscripten=compiler, pack=options.pack_version,
                   node=node_version, browsers=browsers, result=result, sha256=hashes)
    if options.aot_tool:
        tool = options.aot_tool.resolve()
        private = tool.parent.parent / "share/novaclr"
        summary["static_matrix"] = verify_static_matrix(
            out, run, em, python, node, dotnet, csc, ref, options.browser,
            source_root, sdk, library, tool, private, options.cases, options.probe,
            options.calls)
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
