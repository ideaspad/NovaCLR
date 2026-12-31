"""Compile and run single-threaded core CTests on Wasm32 against libnovaclr.a.

python -B tests/kernel/targets/verify_wasm_ctests.py --prefix <wasm-relocated>
    --packs <dotnet/packs> --cases <KernelCases.dll> --probe <Probe.dll>
    [--browser <chrome.exe>] --out <new-dir>
"""

import argparse
import base64
import concurrent.futures
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys


HERE = Path(__file__).resolve().parent

# Single-threaded, 32-bit-clean core CTests compiled with -Wall -Wextra -Werror
# -fwasm-exceptions and linked directly against Wasm32 libnovaclr.a (46 tests).
WASM_CTESTS = [
    ("abi", "tests/kernel/abi/contract.c", ()),
    ("generation", "tests/kernel/abi/generation.cpp", ()),
    ("signature", "tests/kernel/metadata/signature_test.cpp", ()),
    ("tables", "tests/kernel/metadata/tables_test.cpp", ()),
    ("decode_test", "tests/kernel/ir/decode_test.cpp", ()),
    ("verify_test", "tests/kernel/ir/verify_test.cpp", ()),
    ("block_decode", "tests/kernel/il/block_decode_test.cpp", ()),
    ("tail_decode", "tests/kernel/il/tail_decode_test.cpp", ()),
    ("tail_slot_test", "tests/kernel/ir/tail_slot_test.cpp", ()),
    ("typed_verify", "tests/kernel/ir/typed_verify_test.cpp", ()),
    ("tail_verify", "tests/kernel/ir/tail_verify_test.cpp", ()),
    ("numeric_decode", "tests/kernel/il/numeric_decode_test.cpp", ()),
    ("block_transfer", "tests/kernel/ir/block_transfer_test.cpp", ()),
    ("block_test", "tests/kernel/vm/block_test.cpp", ()),
    ("float_machine_test", "tests/kernel/ir/float_machine_test.cpp", ()),
    ("float_transfer_test", "tests/kernel/ir/float_transfer_test.cpp", ()),
    ("numeric_machine_test", "tests/kernel/ir/numeric_machine_test.cpp", ()),
    ("numeric_transfer_test", "tests/kernel/ir/numeric_transfer_test.cpp", ()),
    ("encoding", "tests/kernel/ir/encoding_test.cpp", ()),
    ("execute_test", "tests/kernel/ir/execute_test.cpp", ()),
    ("stack", "tests/kernel/vm/stack_test.cpp", ()),
    ("deferred_test", "tests/kernel/gc/deferred_test.cpp", ()),
    ("layout", "tests/kernel/types/layout_test.cpp", ()),
    ("exception_test", "tests/kernel/vm/exception_test.cpp", ()),
    ("local_alloc", "tests/kernel/vm/local_alloc_test.cpp", ()),
    ("managed_width", "tests/kernel/vm/managed_width_test.cpp", ()),
    ("write_summary", "tests/kernel/il/write_summary_test.cpp", ()),
    ("borrow", "tests/kernel/ir/borrow_test.cpp", ()),
    ("managed_verify", "tests/kernel/ir/managed_verify_test.cpp", ()),
    ("fnptr_aot_test", "tests/kernel/ir/fnptr_aot_test.cpp", ()),
    ("transfer", "tests/kernel/ir/transfer_test.cpp", ()),
    ("facts", "tests/kernel/il/facts_test.cpp", ()),
    ("float_facts_test", "tests/kernel/il/float_facts_test.cpp", ()),
    ("pressure_test", "tests/kernel/gc/pressure_test.cpp", ()),
    ("frame_borrow", "tests/kernel/typed/frame_borrow_test.cpp", ()),
    ("incremental_test", "tests/kernel/gc/incremental_test.cpp", ()),
    ("pe", "tests/kernel/metadata/pe_test.cpp", ("cases", "probe")),
    ("image", "tests/kernel/metadata/image_test.cpp", ("cases", "probe")),
    ("prepare", "tests/kernel/ir/prepare_test.cpp", ("cases",)),
    ("instantiation", "tests/kernel/types/instantiation_test.cpp", ("cases", "probe")),
    ("obligations", "tests/kernel/ir/obligations_test.cpp", ("cases",)),
    ("plan", "tests/kernel/ir/plan_test.cpp", ("cases",)),
    ("driver", "tests/kernel/vm/call_driver_test.cpp", ("cases",)),
    ("cache", "tests/kernel/abi/cache.cpp", ("cases", "probe")),
    ("eh_verify_test", "tests/kernel/il/eh_verify_test.cpp", ("cases",)),
    ("seal_eviction_order_test", "tests/kernel/static/seal_eviction_order_test.cpp",
     ("cases", "probe")),
]

# Audited exclusions kept explicit rather than weakening x64/thread/Win32 assertions (23 of 69 non-framework CTests).
EXCLUDED_CTESTS = [
    # WIN32-only (7)
    ("atomic_bits", "tests/kernel/vm/atomic_bits_test.cpp", "WIN32 x64 only"),
    ("atomic_gc", "tests/kernel/vm/atomic_gc_test.cpp", "WIN32 x64 only"),
    ("batch", "tests/kernel/batch/batch_test.cpp", "WIN32 x64 only"),
    ("windows_locale", "tests/kernel/pal/windows_locale_test.cpp", "WIN32 only"),
    ("timer_producer", "tests/kernel/threading/timer_producer_test.cpp", "WIN32 only"),
    ("timer_vm", "tests/kernel/threading/timer_vm_test.cpp", "WIN32 x64 only"),
    ("timer_context", "tests/kernel/threading/timer_context_test.cpp", "WIN32 x64 only"),
    # Multi-threaded std::thread tests (11; Wasm32 build is single-threaded)
    ("ownership", "tests/kernel/abi/ownership.cpp", "spawns std::thread for thread-local ownership races"),
    ("faults", "tests/kernel/abi/faults.cpp", "spawns std::thread for foreign-thread owner isolation"),
    ("static", "tests/kernel/vm/static_test.cpp", "spawns std::thread for concurrent cctor races"),
    ("monitor", "tests/kernel/vm/monitor_test.cpp", "spawns std::thread for monitor ownership transfer"),
    ("resource_ownership", "tests/kernel/vm/resource_ownership_test.cpp", "spawns std::thread for concurrent close/drain"),
    ("gate", "tests/kernel/threading/gate_test.cpp", "spawns std::thread"),
    ("gate_heap", "tests/kernel/threading/gate_heap_test.cpp", "spawns std::thread"),
    ("completion", "tests/kernel/threading/completion_test.cpp", "spawns std::thread"),
    ("callback", "tests/kernel/threading/callback_test.cpp", "spawns std::thread"),
    ("callback_gate", "tests/kernel/threading/callback_gate_test.cpp", "spawns std::thread"),
    ("incremental_gate", "tests/kernel/gc/incremental_gate_test.cpp", "spawns std::thread"),
    # x64-literal GC/VM tests kept explicit (5; 32-bit equivalents covered by objects.cpp, target_layout.cpp, managed_width, block, pressure, exception)
    ("heap", "tests/kernel/gc/heap_test.cpp", "hardcodes x64 LayoutTarget{8, 8} and 8-byte slot/block literals"),
    ("access", "tests/kernel/vm/access_test.cpp", "hardcodes x64 LayoutTarget{8, 8} and 8-byte slot literals"),
    ("managed_values", "tests/kernel/vm/managed_values_test.cpp", "hardcodes x64 LayoutTarget{8, 8} and 8-byte slot literals"),
    ("managed_move", "tests/kernel/vm/managed_move_test.cpp", "hardcodes x64 LayoutTarget{8, 8} and 8-byte slot literals"),
    ("incremental_access", "tests/kernel/vm/incremental_access_test.cpp", "hardcodes x64 LayoutTarget{8, 8} and 8-byte slot literals"),
]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=HERE.parents[2])
    parser.add_argument("--prefix", required=True, type=Path)
    parser.add_argument("--packs", required=True, type=Path)
    parser.add_argument("--pack-version", default="10.0.16")
    parser.add_argument("--cases", required=True, type=Path)
    parser.add_argument("--probe", required=True, type=Path)
    parser.add_argument("--browser", action="append", default=[])
    parser.add_argument("--node", default="node")
    parser.add_argument("--filter", default="", help="Optional substring filter on test names")
    parser.add_argument("--include-excluded", action="store_true",
                        help="Diagnostic mode: also attempt excluded x64/threaded tests")
    parser.add_argument("--jobs", type=int, default=4,
                        help="Parallel worker count for compiling and running tests (default: 4)")
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()

    source = args.source.resolve()
    sys.path.insert(0, str(source / "tests/kernel/targets"))
    from verify_wasm import CASES, PROBE, configure, digest, executable

    out = args.out.resolve()
    if out.is_relative_to(source) or out.is_relative_to(HERE.parents[2]):
        parser.error("Use a new directory outside the checkout")
    cases_bytes = args.cases.read_bytes()
    probe_bytes = args.probe.read_bytes()
    if digest(cases_bytes) != CASES:
        parser.error("Expected original KernelCases.dll from the reference suite")
    if digest(probe_bytes) != PROBE:
        parser.error("Expected original Probe.dll from the reference suite")

    out.mkdir(parents=True, exist_ok=False)
    prefix = args.prefix.resolve()
    library = prefix / "lib/libnovaclr.a"
    if not library.is_file():
        raise FileNotFoundError(library)
    prefix_header = prefix / "include/novaclr/api.h"
    source_header = source / "include/novaclr/api.h"
    if digest(prefix_header.read_bytes()) != digest(source_header.read_bytes()):
        raise ValueError(
            "Source tree include/novaclr/api.h differs from --prefix; pass matching --source")
    shutil.copyfile(args.cases, out / "KernelCases.dll")
    shutil.copyfile(args.probe, out / "Probe.dll")

    node = executable(args.node)
    env, em, python = configure(args.packs.resolve(), args.pack_version, node, out)

    def run(label, *command, timeout=180):
        log = out / f"{label}.log"
        with log.open("wb") as output:
            result = subprocess.run(command, cwd=out, env=env, stdout=output,
                                    stderr=subprocess.STDOUT, timeout=timeout, check=False)
        text = log.read_text(encoding="utf-8", errors="replace").strip()
        return result.returncode, text, log

    compiler_rc, compiler_out, _ = run("emcc", python, "-B", em / "em++.py", "--version")
    if compiler_rc:
        raise RuntimeError(f"em++ --version failed: {compiler_out}")
    node_rc, node_ver, _ = run("node-version", node, "--version")
    if node_rc:
        raise RuntimeError(f"node --version failed: {node_ver}")

    selected = list(WASM_CTESTS)
    if args.include_excluded:
        for name, rel, _ in EXCLUDED_CTESTS:
            fixtures = ("cases", "probe") if name == "faults" else ()
            selected.append((name, rel, fixtures))
    if args.filter:
        selected = [row for row in selected if args.filter in row[0]]
    if not selected:
        raise ValueError(f"No Wasm32 CTests matched filter {args.filter!r}")

    fixture_map = {"cases": "KernelCases.dll", "probe": "Probe.dll"}

    def run_one(item):
        name, rel_path, fixtures = item
        src = source / rel_path
        if not src.is_file():
            raise FileNotFoundError(src)
        obj = f"{name}.o"
        js = f"{name}.js"
        wasm_file = out / f"{name}.wasm"

        is_c = src.suffix == ".c"
        tool = em / ("emcc.py" if is_c else "em++.py")
        std_flags = ["-std=c11"] if is_c else ["-std=c++17", "-fwasm-exceptions"]
        rc, text, log = run(
            f"{name}-compile", python, "-B", tool, *std_flags, "-O1",
            "-Wall", "-Wextra", "-Werror",
            "-I", source / "src", "-I", prefix / "include",
            "-c", src, "-o", obj)
        if rc:
            msg = text.splitlines()[-1] if text else rc
            print(f"FAIL {name} (compile): {msg}", flush=True)
            return (f"{name}: compile failed ({log.name})",
                    {"name": name, "source": rel_path, "status": "compile_fail",
                     "log": log.name, "output": text[-800:]})

        embed_flags = []
        cli_args = []
        for key in fixtures:
            fname = fixture_map[key]
            embed_flags.extend(["--embed-file", f"{fname}@{fname}"])
            cli_args.append(fname)

        rc, text, log = run(
            f"{name}-link", python, "-B", em / "em++.py", "-O1", "-std=c++17",
            "-fwasm-exceptions", "-sMODULARIZE=1", "-sEXPORT_NAME=createTest",
            "-sALLOW_MEMORY_GROWTH=1", "-sEXIT_RUNTIME=1", "-sINVOKE_RUN=0",
            "-sEXPORTED_RUNTIME_METHODS=callMain",
            *embed_flags, obj, library, "-o", js)
        if rc:
            msg = text.splitlines()[-1] if text else rc
            print(f"FAIL {name} (link): {msg}", flush=True)
            return (f"{name}: link failed ({log.name})",
                    {"name": name, "source": rel_path, "status": "link_fail",
                     "log": log.name, "output": text[-800:]})

        wasm_bytes = wasm_file.read_bytes()
        wasm_sha = digest(wasm_bytes)
        args_json = json.dumps(cli_args)
        runner = (
            "const bytes = s => Uint8Array.from(atob(s), c => c.charCodeAt(0));\n"
            "async function runCase(factory) {\n"
            "  const out = [];\n"
            "  let exitCode = null;\n"
            "  const mod = await factory({\n"
            f"    wasmBinary: bytes('{base64.b64encode(wasm_bytes).decode('ascii')}'),\n"
            "    print: s => out.push(String(s)),\n"
            "    printErr: s => out.push(String(s)),\n"
            "    onExit: code => { exitCode = code; },\n"
            "  });\n"
            "  let rc = 0;\n"
            "  try {\n"
            f"    rc = mod.callMain({args_json});\n"
            "  } catch (e) {\n"
            "    if (e && typeof e.status === 'number') {\n"
            "      rc = e.status;\n"
            "    } else {\n"
            "      throw e;\n"
            "    }\n"
            "  }\n"
            "  const finalCode = exitCode !== null ? exitCode : rc;\n"
            "  if (finalCode !== 0) {\n"
            "    throw new Error('exit ' + finalCode + ': ' + out.join(' | '));\n"
            "  }\n"
            f"  return 'PASS {name}' + (out.length ? ' | ' + out.join(' | ') : '');\n"
            "}\n"
        )
        cjs = out / f"{name}.cjs"
        cjs.write_text(
            runner + f"runCase(require('./{js}')).then(console.log).catch(e => {{"
            "console.error(String(e)); process.exitCode = 1;});\n",
            encoding="utf-8")
        rc, node_out, log = run(f"{name}-node", node, cjs)
        if rc or not node_out.startswith(f"PASS {name}"):
            msg = node_out.splitlines()[-1] if node_out else rc
            print(f"FAIL {name} (node): {msg}", flush=True)
            return (f"{name}: node failed ({log.name})",
                    {"name": name, "source": rel_path, "status": "node_fail",
                     "wasm_sha256": wasm_sha, "log": log.name, "output": node_out[-800:]})

        browsers_passed = []
        if args.browser:
            html = out / f"{name}.html"
            html.write_text(
                f'<!doctype html><body>pending<script src="{js}"></script><script>\n'
                + runner
                + "runCase(createTest).then(s => { document.body.textContent = s; }, "
                "e => { document.body.textContent = 'FAIL ' + String(e); });</script></body>",
                encoding="utf-8")
            for i, browser in enumerate(args.browser):
                rc, dom, blog = run(
                    f"{name}-browser-{i}", executable(browser), "--headless", "--no-first-run",
                    "--disable-background-networking", f"--user-data-dir={out / f'{name}-prof-{i}'}",
                    "--virtual-time-budget=20000", "--dump-dom", html.as_uri())
                match = re.search(r"<body>([^<]*)</body>", dom)
                body = match.group(1) if match else ""
                if rc or not body.startswith(f"PASS {name}"):
                    print(f"FAIL {name} (browser-{i}): {body or rc}", flush=True)
                    return (f"{name}: browser-{i} failed ({blog.name})",
                            {"name": name, "source": rel_path, "status": "browser_fail",
                             "wasm_sha256": wasm_sha, "log": blog.name, "output": body[-800:]})
                browsers_passed.append(str(browser))

        print(f"PASS {name} ({wasm_sha[:12]}...)", flush=True)
        return (None, {
            "name": name,
            "source": rel_path,
            "source_sha256": digest(src.read_bytes()),
            "wasm_sha256": wasm_sha,
            "status": "pass",
            "node_output": node_out,
            "browsers": browsers_passed,
        })

    jobs = max(1, args.jobs)
    if jobs == 1:
        outcomes = [run_one(item) for item in selected]
    else:
        with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
            outcomes = list(pool.map(run_one, selected))
    failures = [err for err, _ in outcomes if err is not None]
    results = [res for _, res in outcomes]

    summary = {
        "target": "wasm32",
        "emscripten": compiler_out.splitlines()[0],
        "node": node_ver,
        "library_sha256": digest(library.read_bytes()),
        "header_sha256": digest((prefix / "include/novaclr/api.h").read_bytes()),
        "passed": sum(1 for r in results if r["status"] == "pass"),
        "total": len(results),
        "excluded": [{"name": n, "source": p, "reason": r} for n, p, r in EXCLUDED_CTESTS],
        "results": results,
        "failures": failures,
    }
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(f"Wasm32 CTests: {summary['passed']}/{summary['total']} passed "
          f"({len(EXCLUDED_CTESTS)} explicitly excluded for x64/thread assumptions)", flush=True)
    if failures:
        raise SystemExit("Wasm32 CTests failed: " + "; ".join(failures))


if __name__ == "__main__":
    main()
