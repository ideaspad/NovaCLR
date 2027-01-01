"""Live Wasm32 pure-software SIMD & System.Numerics execution parity verifier (ADR-0033).

python -B tests/kernel/targets/verify_wasm_simd.py --prefix <wasm-relocated>
    --packs <dotnet/packs> --fx <win-x64 shared/Microsoft.NETCore.App/10.0.14>
    --cases <KernelCases.dll> [--x64-prefix <win-x64-sdk>]
    [--browser <chrome.exe>] --out <new-dir>

Links tests/kernel/targets/wasm_simd_test.cpp directly against Wasm32 libnovaclr.a
(-std=c++17 -O2 -Wall -Wextra -Werror -fwasm-exceptions), executes on Node and
optional Headless Chrome, verifies zero forbidden OS symbols in simd_views.cpp.o
and matrix_views.cpp.o, verifies FROZEN_CACHE libc.a is untouched, and (when
--x64-prefix is supplied) proves bit-exact Win-x64 == Wasm32 Node == Chrome parity.
"""

import argparse
import base64
import json
import os
from pathlib import Path
import re
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE))
from verify_wasm import CASES, WINDOWS, configure, digest, executable


DRIVER = """
const bytesFromB64 = s => {
    const raw = atob(s);
    const out = new Uint8Array(raw.length);
    for (let i = 0; i < raw.length; i++) out[i] = raw.charCodeAt(i);
    return out;
};
async function runSimd(factory, wasmB64, files) {
    const lines = [];
    let exitCode = null;
    const mod = await factory({
        wasmBinary: bytesFromB64(wasmB64),
        print: s => lines.push(String(s)),
        printErr: s => lines.push(String(s)),
        onExit: code => { exitCode = code; },
    });
    for (const [name, b64] of Object.entries(files)) {
        mod.FS_createDataFile("/", name, bytesFromB64(b64), true, false);
    }
    let rc = 0;
    try {
        rc = mod.callMain([]);
    } catch (e) {
        if (e && typeof e.status === "number") rc = e.status;
        else throw e;
    }
    const finalCode = exitCode !== null ? exitCode : rc;
    if (finalCode !== 0) {
        throw new Error("exit " + finalCode + ": " + lines.join(" | "));
    }
    return lines.join("\\n");
}
"""

ALLOWED_EXT_PREFIXES = (
    "novaclr::",
    "std::",
    "operator new",
    "operator delete",
    "__cxa_",
    "__cxxabiv1::",
    "vtable for __cxxabiv1::",
    "vtable for std::",
    "typeinfo for std::",
    "__stack_pointer",
    "__memory_base",
    "__table_base",
    "__indirect_function_table",
    "__cpp_exception",
    "memcpy",
    "memmove",
    "memset",
    "memcmp",
    "memchr",
    "strlen",
)


def parity_lines(text):
    return [line.strip() for line in text.splitlines() if line.strip().startswith("PARITY ")]


def audit_simd_objects(out, env, wasm_bin, library):
    llvm_ar = wasm_bin / "llvm-ar.exe"
    llvm_nm = wasm_bin / "llvm-nm.exe"
    if not llvm_ar.is_file():
        llvm_ar = wasm_bin / "llvm-ar"
        llvm_nm = wasm_bin / "llvm-nm"
    members = subprocess.check_output([str(llvm_ar), "t", str(library)], env=env, text=True).splitlines()
    audit = {}
    obj_dir = out / "obj-audit"
    obj_dir.mkdir(parents=True, exist_ok=True)
    for member in ("simd_views.cpp.o", "matrix_views.cpp.o"):
        if member not in members:
            raise RuntimeError(f"Missing {member} in {library}")
        subprocess.run([str(llvm_ar), "x", str(library), member], cwd=obj_dir, env=env, check=True)
        nm_out = subprocess.check_output(
            [str(llvm_nm), "-u", "--demangle", str(obj_dir / member)], env=env, text=True
        ).splitlines()
        forbidden = []
        for raw in nm_out:
            sym = raw.strip()
            if sym.startswith("U "):
                sym = sym[2:].strip()
            if not sym:
                continue
            if not any(sym.startswith(prefix) for prefix in ALLOWED_EXT_PREFIXES):
                forbidden.append(sym)
        if forbidden:
            raise RuntimeError(f"Forbidden external symbols in {member}: {forbidden}")
        audit[member] = {"undefined_count": len(nm_out), "forbidden_os_symbols": 0}
    return audit


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=ROOT)
    parser.add_argument("--prefix", type=Path, required=True, help="Relocated Wasm32 install prefix")
    parser.add_argument("--packs", type=Path, required=True)
    parser.add_argument("--pack-version", default="10.0.16")
    parser.add_argument("--fx", type=Path, required=True, help="Win-x64 .NET 10.0.14 framework directory")
    parser.add_argument("--cases", type=Path, required=True)
    parser.add_argument("--x64-prefix", type=Path, default=None,
                        help="Optional Win-x64 SDK prefix (lib/novaclr.lib) for native bit-exact parity")
    parser.add_argument("--node", default="node")
    parser.add_argument("--browser", action="append", default=[])
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()

    source = args.source.resolve()
    out = args.out.resolve()
    if out.is_relative_to(source) or out.is_relative_to(ROOT):
        parser.error("Use a new external directory outside the checkout")
    out.mkdir(parents=True, exist_ok=False)

    prefix = args.prefix.resolve()
    library = prefix / "lib/libnovaclr.a"
    header = prefix / "include/novaclr/api.h"
    if not library.is_file() or not header.is_file():
        raise FileNotFoundError(f"Incomplete Wasm32 prefix: {prefix}")
    if digest(header.read_bytes()) != digest((source / "include/novaclr/api.h").read_bytes()):
        raise ValueError("Source tree include/novaclr/api.h differs from --prefix; pass matching --source")

    packs = args.packs.resolve()
    libc_path = (packs / "Microsoft.NET.Runtime.Emscripten.3.1.56.Cache.win-x64" /
                 args.pack_version / "tools/emscripten/cache/sysroot/lib/wasm32-emscripten/libc.a")
    if not libc_path.is_file():
        raise FileNotFoundError(f"Missing FROZEN_CACHE libc.a: {libc_path}")
    libc_before = digest(libc_path.read_bytes())

    wasm_bin = packs / "Microsoft.NET.Runtime.Emscripten.3.1.56.Sdk.win-x64" / args.pack_version / "tools/bin"
    node = executable(args.node)
    env, em, python = configure(packs, args.pack_version, node, out)

    def run(label, *command, run_env=None, timeout=240):
        log = out / f"{label}.log"
        with log.open("wb") as stream:
            proc = subprocess.run(command, cwd=out, env=run_env or env, stdout=stream,
                                  stderr=subprocess.STDOUT, timeout=timeout, check=False)
        text = log.read_text(encoding="utf-8", errors="replace").strip()
        if proc.returncode:
            raise RuntimeError(f"{log.name} exit {proc.returncode}\n{text[-1800:]}")
        return text

    # 1. Audit Wasm32 simd_views.cpp.o and matrix_views.cpp.o inside libnovaclr.a.
    symbol_audit = audit_simd_objects(out, env, wasm_bin, library)

    # 2. Verify pinned CoreLib & KernelCases fixtures (supplied to runtime MEMFS only).
    core_bytes = (args.fx / "System.Private.CoreLib.dll").read_bytes()
    cases_bytes = args.cases.read_bytes()
    if digest(core_bytes) != WINDOWS["System.Private.CoreLib.dll"]:
        raise ValueError("Unexpected System.Private.CoreLib.dll digest")
    if digest(cases_bytes) != CASES:
        raise ValueError("Unexpected KernelCases.dll digest")
    files = {
        "System.Private.CoreLib.dll": base64.b64encode(core_bytes).decode("ascii"),
        "KernelCases.dll": base64.b64encode(cases_bytes).decode("ascii"),
    }
    (out / "inputs.js").write_text("const simdFiles = " + json.dumps(files) + ";\n", encoding="utf-8")

    # 3. Compile & link wasm_simd_test.cpp on Wasm32 (-O2 -Wall -Wextra -Werror -fwasm-exceptions).
    compiler = run("compiler", python, "-B", em / "em++.py", "--version").splitlines()[0]
    node_ver = run("node-version", node, "--version")
    test_src = source / "tests/kernel/targets/wasm_simd_test.cpp"
    run("wasm-compile", python, "-B", em / "em++.py", "-std=c++17", "-O2",
        "-Wall", "-Wextra", "-Werror", "-fwasm-exceptions",
        "-I", source / "src", "-I", prefix / "include",
        "-c", test_src, "-o", "wasm_simd_test.o")
    run("wasm-link", python, "-B", em / "em++.py", "-O2", "-std=c++17", "-fwasm-exceptions",
        "-sMODULARIZE=1", "-sEXPORT_NAME=createSimdTest",
        "-sALLOW_MEMORY_GROWTH=1", "-sEXIT_RUNTIME=1", "-sINVOKE_RUN=0",
        "-sEXPORTED_RUNTIME_METHODS=callMain,FS_createDataFile",
        "wasm_simd_test.o", library, "-o", "wasm_simd_test.js")

    wasm_bytes = (out / "wasm_simd_test.wasm").read_bytes()
    wasm_sha = digest(wasm_bytes)
    wasm_b64 = base64.b64encode(wasm_bytes).decode("ascii")
    (out / "wasm_bin.js").write_text(f"const simdWasmB64 = '{wasm_b64}';\n", encoding="utf-8")

    # 4. Run on Node.
    cjs = out / "run_node.cjs"
    cjs.write_text(
        (out / "inputs.js").read_text(encoding="utf-8")
        + (out / "wasm_bin.js").read_text(encoding="utf-8")
        + DRIVER
        + 'runSimd(require("./wasm_simd_test.js"), simdWasmB64, simdFiles)'
        + '.then(s => console.log(s)).catch(e => { console.error(String(e)); process.exitCode = 1; });\n',
        encoding="utf-8")
    node_out = run("node", node, cjs)
    node_parity = parity_lines(node_out)
    if not node_parity or "PASS wasm32 pure-software SIMD" not in node_out:
        raise RuntimeError(f"Unexpected Node SIMD output:\n{node_out}")
    print(f"Node ({node_ver}): {len(node_parity)} PARITY lines OK, wasm {wasm_sha[:12]}...", flush=True)

    # 5. Run on Headless Chrome (if requested) and assert byte-exact Node == Chrome parity.
    browsers = []
    if args.browser:
        html = out / "run_browser.html"
        html.write_text(
            '<!doctype html><body>pending'
            '<script src="wasm_simd_test.js"></script>'
            '<script src="inputs.js"></script>'
            '<script src="wasm_bin.js"></script>'
            '<script>\n' + DRIVER
            + 'runSimd(createSimdTest, simdWasmB64, simdFiles).then(s => {'
            + 'document.body.textContent = navigator.userAgent + "\\n" + s;'
            + '}, e => { document.body.textContent = "FAIL " + String(e); });'
            + '</script></body>',
            encoding="utf-8")
        for i, browser in enumerate(args.browser):
            dom = run(f"browser-{i}", executable(browser), "--headless", "--no-first-run",
                      "--disable-background-networking", f"--user-data-dir={out / f'prof-{i}'}",
                      "--virtual-time-budget=20000", "--dump-dom", html.as_uri())
            match = re.search(r"<body>([\s\S]*?)</body>", dom)
            body = match.group(1) if match else ""
            body_lines = body.splitlines()
            if not body_lines or "PASS wasm32 pure-software SIMD" not in body:
                raise RuntimeError(f"Browser-{i} failed:\n{body[-1200:]}")
            ua = body_lines[0].strip()
            browser_text = "\n".join(body_lines[1:]).strip()
            if browser_text != node_out.strip():
                raise RuntimeError(f"Browser-{i} transcript drifted from Node!\n"
                                   f"Node:\n{node_out}\nBrowser:\n{browser_text}")
            browsers.append(ua)
            print(f"Browser ({ua}): exact Node == Chrome parity OK", flush=True)

    # 6. Optional native Win-x64 build & bit-exact Win-x64 == Wasm32 parity check.
    x64_evidence = None
    if args.x64_prefix is not None:
        x64_prefix = args.x64_prefix.resolve()
        x64_lib = x64_prefix / "lib/novaclr.lib"
        if not x64_lib.is_file():
            raise FileNotFoundError(x64_lib)
        # Restore host PATH/INCLUDE/LIB from parent process for cl.exe.
        host_env = os.environ.copy()
        run("x64-link", "cl", "/nologo", "/std:c++17", "/O2", "/MD", "/EHsc",
            "/W4", "/WX", "/utf-8", "/I", source / "src", "/I", x64_prefix / "include",
            test_src, x64_lib, "bcrypt.lib", "/Fe:wasm_simd_test_x64.exe", run_env=host_env)
        x64_out = run("x64-run", out / "wasm_simd_test_x64.exe", args.fx.resolve(), run_env=host_env)
        x64_parity = parity_lines(x64_out)
        if "PASS win-x64 pure-software SIMD" not in x64_out:
            raise RuntimeError(f"Unexpected Win-x64 SIMD output:\n{x64_out}")
        if x64_parity != node_parity:
            raise RuntimeError(f"Win-x64 vs Wasm32 parity mismatch!\n"
                               f"Win-x64: {x64_parity}\nWasm32:  {node_parity}")
        x64_evidence = {
            "library_sha256": digest(x64_lib.read_bytes()),
            "exe_sha256": digest((out / "wasm_simd_test_x64.exe").read_bytes()),
            "parity_lines": len(x64_parity),
            "bit_exact_match": True,
        }
        print(f"Win-x64 MSVC: bit-exact Win-x64 == Wasm32 parity ({len(x64_parity)} lines) OK", flush=True)

    # 7. Verify FROZEN_CACHE libc.a remained untouched.
    libc_after = digest(libc_path.read_bytes())
    if libc_after != libc_before:
        raise RuntimeError(f"FROZEN_CACHE libc.a mutated: {libc_before} -> {libc_after}")

    summary = {
        "target": "wasm32",
        "compiler": compiler,
        "node": node_ver,
        "browsers": browsers,
        "library_sha256": digest(library.read_bytes()),
        "header_sha256": digest(header.read_bytes()),
        "test_source_sha256": digest(test_src.read_bytes()),
        "wasm_sha256": wasm_sha,
        "wasm_bytes": len(wasm_bytes),
        "frozen_cache_libc_sha256": libc_after,
        "frozen_cache_intact": True,
        "symbol_audit": symbol_audit,
        "parity_lines": node_parity,
        "x64_parity": x64_evidence,
    }
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(f"PASS verify_wasm_simd ({len(node_parity)} parity vectors, "
          f"browsers={len(browsers)}, x64_parity={x64_evidence is not None})", flush=True)


if __name__ == "__main__":
    main()
