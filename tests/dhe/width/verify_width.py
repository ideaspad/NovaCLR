"""Verify TASK-052 static DHE width round trips on MSVC x64 and Node Wasm32.

Run in a Release x64 developer environment with these four arguments:
source root, directory of novaclr_aotc.exe and its bridge, novaclr.lib,
and a fresh output directory. Requires .NET 10.0.403 with the 10.0.14
runtime and Emscripten packs, Python 3.11+, dumpbin and Node. Fails on
a missing tool, changed fixture, unknown machine edge or mismatched row.
"""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
VARIANTS = ("BASE", "MOVE", "MULTIPLY", "REBIND")
MODES = ("stable", "direct", "inline")
INT_MIN = -(1 << 31)
INT_MAX = (1 << 31) - 1


def inputs():
    # Cover both sides of each checked multiply, add and final narrowing.
    values = set(range(-500, 501)) | {-1_000_000_000, 1_000_000_000}
    for scale in (2, 4, 5, 6, 7):
        for sign in (-1, 1):
            limit = sign * ((1 << 32) // scale)
            values.update(i for i in range(limit - 3, limit + 4) if INT_MIN <= i <= INT_MAX)
    return sorted(values)


def expected(variant, value, word32):
    product = value * (3 if variant == "MULTIPLY" else 2)
    if word32 and not INT_MIN <= product <= INT_MAX:
        return 6, 0, 20, 17
    total = product + (value >> (1 if word32 else 33))
    if not INT_MIN <= total <= INT_MAX:
        return (6, 0, 21, 18) if word32 else (6, 0, 22, 19)
    result = total + (8 if variant == "REBIND" else -2)
    return 0, (result - INT_MIN) % (1 << 32) + INT_MIN, 0, 28


def build_fixtures(run, root, out):
    def build(variant, source, *options):
        folder = out / variant
        folder.mkdir()
        project = folder / "Rules.csproj"
        shutil.copyfile(root / "docs/examples/DheStudy/Variant/Rules.csproj", project)
        shutil.copyfile(HERE / source, folder / "Rules.cs")
        run("dotnet", "build", project, "-c", "Release", "-m:1", "--disable-build-servers",
            "-p:NuGetAudit=false", "-p:Platform=AnyCPU", "-p:Variant=" + variant,
            "-o", folder / "out", "-v:q", *options)
        return folder / "out" / "Rules.dll"

    dlls = [build(v, "Rules.cs.in") for v in VARIANTS]
    oracle = build("ORACLE", "Oracle.cs.in", "-p:OutputType=Exe")
    return dlls, oracle


def reference(run, out, values, dlls, oracle):
    rows = run("dotnet", "--fx-version", "10.0.14", oracle, out / "inputs.txt", *dlls)
    (out / "reference.txt").write_text(rows, encoding="ascii")
    keys = [(v, p) for v in VARIANTS for p in values]
    for (v, p), line in zip(keys, rows.splitlines(), strict=True):
        check = [v, str(p)]
        for word32 in (False, True):
            status, value, _, _ = expected(v, p, word32)
            check.append("overflow" if status else str(value))
        if line.split() != check:
            raise ValueError(("reference/model mismatch", line, check))


def check_rows(out, name, rows, values, word32, mode):
    (out / (name + ".txt")).write_text(rows, encoding="ascii")
    counts = {20: 0, 21: 0, 22: 0}
    keys = [(v, p) for v in (*VARIANTS, "RESTORE") for p in values]
    for (v, p), line in zip(keys, rows.splitlines(), strict=True):
        status, value, offset, steps = expected(v, p, word32)
        if status:
            counts[offset] += 1
        entries = 2 if status else 3
        ir = (1 if mode == "stable" else 2) if v in ("MULTIPLY", "REBIND") else 0
        correct = [v, p, status, value, offset, steps, entries - ir, ir]
        if line.split() != list(map(str, correct)):
            raise ValueError((name, "wrong execution row", line, correct))
    print(name, "PASS", len(keys), "overflows by IL", counts, flush=True)


def wasm_edges(wat, mode):
    # The original C++ symbols must survive as distinct table entries, even
    # when Tick embeds Damage. Observe the final linked WebAssembly module.
    names = [f"$legacy_{0x06000001 + i}" for i in range(4)]
    blocks = wat.split("\n (func ")[1:]
    elements = "\n".join(line for line in wat.splitlines() if line.startswith(" (elem "))
    expected_calls = [[names[2] if mode == "inline" else names[1]], [names[2]], [], []]
    for name, expected_targets in zip(names, expected_calls, strict=True):
        found = [b for b in blocks if b.startswith(name + " ")]
        if len(found) != 1 or elements.count(name) != 1:
            raise ValueError(("missing direct symbol or slot", name))
        if not re.fullmatch(re.escape(name) + r" \(param \$\d+ i32\) \(result i32\)", found[0].splitlines()[0]):
            raise ValueError(("unexpected direct prototype", name))
        targets = re.findall(r"\(call (\$legacy_\d+)\b", found[0])
        if targets != expected_targets:
            raise ValueError(("wrong direct edges", name, targets, expected_targets))
        print(name, "calls", targets, flush=True)


def verify_matrix(root, tools, lib, out, prepare):
    out.mkdir(parents=True)
    sys.path.insert(0, str(root / "tests/aot"))
    sys.path.insert(0, str(root / "tests/dhe/legacy"))
    import generate
    import verify
    import verify_x64
    import wasm

    env = os.environ.copy()
    env.update(TEMP=str(out), TMP=str(out), EMCC_CORES="1", BINARYEN_CORES="1")

    def run(*command):
        print(subprocess.list2cmdline(command), flush=True)
        result = subprocess.run(command, cwd=out, env=env, stdout=subprocess.PIPE, timeout=600)
        text = result.stdout.decode("utf-8", errors="replace").replace("\r\n", "\n")
        if result.returncode:
            print(text)
            result.check_returncode()
        return text

    def digest(path):
        print(path.name, hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)

    values = inputs()
    data = out / "inputs.txt"
    data.write_text("".join(f"{p}\n" for p in values), encoding="ascii")
    if run("dotnet", "--version").strip() != "10.0.403":
        raise ValueError("expected .NET SDK 10.0.403")
    dlls, oracle = prepare(run, root, out)
    reference(run, out, values, dlls, oracle)
    tool = tools / "novaclr_aotc.exe"
    for path in (*dlls, tool, lib, tools / "novaclr_aot_bridge.lib", data, out / "reference.txt"):
        digest(path)

    for target in ("native", "wasm32"):
        src = out / (target + "_stable.cpp")
        run(tool, dlls[0], src, target)
        text = src.read_text(encoding="utf-8")
        if text.count("static_cast<int32_t>(sizeof(void*))") != 1:
            raise ValueError("expected native shift mask")
        if target == "native":
            native = text
        elif native.replace('"x64-windows", 64', '"wasm32-emscripten", 32') != text:
            raise ValueError("target-specific scalar lowering")
        for mode in ("direct", "inline"):
            generated = generate.generate(text, mode)
            (out / f"{target}_{mode}.cpp").write_text(generated, encoding="utf-8")

    common = [root / "src/vm/routing/session.cpp", root / "tools/dhe/analyze.cpp", HERE / "width.cpp"]
    flags = ["/nologo", "/std:c++17", "/utf-8", "/W4", "/WX", "/O2", "/Ob2", "/GL", "/EHsc",
             "/MD", "/bigobj", "/permissive-", "/I" + str(root / "src"), "/I" + str(root / "tools")]
    run("cl", *flags, "/c", *common)
    for mode in MODES:
        name = "native_" + mode
        source = out / (name + ".cpp")
        exe = out / (name + ".exe")
        link_map = out / (name + ".map")
        run("cl", *flags, source, *(p.stem + ".obj" for p in common),
            tools / "novaclr_aot_bridge.lib", lib, "/Fe" + exe.name,
            "/link", "/LTCG", "/INCREMENTAL:NO", "/OPT:NOICF", "/MAP:" + link_map.name)
        digest(exe)
        if mode == "stable":
            listing = run("dumpbin", "/nologo", "/disasm:nobytes", exe)
            (out / (name + ".asm")).write_text(listing, encoding="utf-8")
            verify_x64.verify(source.read_text(encoding="utf-8"),
                              link_map.read_text(encoding="utf-8", errors="replace"), listing)
        else:
            report = verify.verify("dumpbin", exe, mode)
            (out / (name + ".edges.txt")).write_text(report + "\n", encoding="utf-8")
            print(report)
        check_rows(out, name, run(exe, *dlls, data, mode), values, False, mode)

    def pack(part):
        name = f"Microsoft.NET.Runtime.Emscripten.3.1.56.{part}.win-x64"
        return Path(os.environ["ProgramFiles"]) / "dotnet/packs" / name / "10.0.14/tools"

    node = shutil.which("node")
    if not node:
        raise RuntimeError("Node required")
    sdk = pack("Sdk")
    env.update(DOTNET_EMSCRIPTEN_LLVM_ROOT=str(sdk / "bin"),
               DOTNET_EMSCRIPTEN_BINARYEN_ROOT=str(sdk), DOTNET_EMSCRIPTEN_NODE_JS=node,
               EM_CACHE=str(pack("Cache") / "emscripten/cache"))
    em = [pack("Python") / "python.exe", sdk / "emscripten/em++.py"]
    print(run(*em, "--version"), run(node, "--version"))
    em += ["-std=c++17", "-fexceptions", "-O2", "-g2", "-Wall", "-Wextra", "-Werror",
           "-I", root / "src", "-I", root / "tools"]
    sources = [root / p for p in wasm.SOURCES if p != "tests/aot/bridge_test.cpp"] + common
    run(*em, "-c", *sources)
    names = ["/" + v + ".dll" for v in VARIANTS] + ["/inputs.txt"]
    embedded = []
    for file, path in zip([*dlls, data], names, strict=True):
        embedded += ["--embed-file", f"{file}@{path}"]
    for mode in MODES:
        name = "wasm32_" + mode
        source = out / (name + ".cpp")
        js = out / (name + ".js")
        binary = out / (name + ".wasm")
        listing = out / (name + ".wat")
        run(*em, "-sENVIRONMENT=node", "-sSTACK_OVERFLOW_CHECK=2", "-sALLOW_MEMORY_GROWTH",
            *embedded, source, *(p.stem + ".o" for p in sources), "-o", js)
        digest(binary)
        run(sdk / "bin/wasm-dis.exe", binary, "-o", listing)
        wat = listing.read_text(encoding="utf-8")
        if mode == "stable":
            wasm.verify_module(source.read_text(encoding="utf-8"), wat, js.read_text(encoding="utf-8"))
        else:
            wasm_edges(wat, mode)
        check_rows(out, name, run(node, js, *names, mode), values, True, mode)

    for v in VARIANTS:
        different = sum(expected(v, p, False) != expected(v, p, True) for p in values)
        print(v, "width differences", different, "of", len(values))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("root", "tools", "library", "out"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    root, tools, lib, out = (args.root.resolve(), args.tools.resolve(),
                             args.library.resolve(), args.out.resolve())
    verify_matrix(root, tools, lib, out, build_fixtures)


if __name__ == "__main__":
    main()
