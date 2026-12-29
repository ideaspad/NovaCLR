"""Run NovaCLR reference AOT in Node. See README.txt for required target inputs."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[3]
SOURCES = (
    "src/base/sha256.cpp",
    "src/metadata/assembly_refs.cpp",
    "src/metadata/image.cpp",
    "src/metadata/pe.cpp",
    "src/metadata/signature.cpp",
    "src/metadata/tables.cpp",
    "src/bcl/net10/corelib.cpp",
    "src/bcl/net10/class_layout.cpp",
    "src/gc/heap.cpp",
    "src/vm/semantics/binding.cpp",
    "src/vm/semantics/span.cpp",
    "src/vm/semantics/exceptions.cpp",
    "src/vm/semantics/execute.cpp",
    "tools/aot/refs/frame.cpp",
    "tools/aot/refs/maps.cpp",
    "tests/aot/refs/refs_test.cpp",
)
ENTRY = ("Arrays", "Select", "i32(i32,i32,i32)")


def report(label, path):
    print(label, path.stat().st_size, "bytes, sha256", hashlib.sha256(path.read_bytes()).hexdigest(),
          flush=True)


def verify_listing(wat, no_inline):
    """Check the named -g2 listing, including the actual shadow-frame operations."""
    blocks = wat.split("\n (func ")[1:]

    def function(prefix):
        found = [block for block in blocks if block.startswith("$novaclr::aot::refs::" + prefix)]
        if len(found) != 1:
            raise ValueError(f"missing or ambiguous function: {prefix}")
        return found[0]

    signature = "(param $0 i32) (param $1 i32) (param $2 i32) (result i32)"
    for token in (100663297, 100663298, 100663299):
        if not no_inline and f"::method_{token}\\28" not in wat:
            if f"(i32.const {token})" not in function("invoke_generated"):
                raise ValueError(f"missing frame identity in optimized body: {token}")
            continue
        body = function(f"method_{token}\\28")
        if not body.splitlines()[0].endswith(signature):
            raise ValueError(f"wrong compiled signature: {token}")
        if "(call $novaclr::aot::refs::Frame::Frame" not in body:
            raise ValueError(f"missing compiled frame: {token}")
    if "(call $novaclr::gc::Frame::set_byref" not in function("Frame::publish"):
        raise ValueError("missing byref root registration")
    step = function("Frame::step")
    if ("(call $novaclr::aot::refs::Frame::publish" not in step or
            "(call $novaclr::gc::Heap::collect" not in step):
        raise ValueError("missing publication or collection at instruction boundary")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("refc", type=Path, help="native novaclr_refc")
    parser.add_argument("dll", type=Path, help="test Arrays.dll")
    parser.add_argument("native", type=Path, help="pinned win-x64 CoreLib")
    parser.add_argument("out", type=Path, help="new output directory")
    parser.add_argument("--wasm32", type=Path, help="pinned Wasm32 CoreLib (omit for refusal only)")
    parser.add_argument("--packs", type=Path, help="installed .NET SDK packs on Windows")
    parser.add_argument("--version", default="10.0.14")
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    env = os.environ.copy()
    node = shutil.which("node")
    if not node:
        parser.error("node is required")
    if args.packs:
        def tools(part):
            return (args.packs.resolve() / f"Microsoft.NET.Runtime.Emscripten.3.1.56.{part}.win-x64"
                    / args.version / "tools")
        sdk = tools("Sdk")
        env.update(
            DOTNET_EMSCRIPTEN_LLVM_ROOT=str(sdk / "bin"),
            DOTNET_EMSCRIPTEN_BINARYEN_ROOT=str(sdk),
            DOTNET_EMSCRIPTEN_NODE_JS=node,
            EM_CACHE=str(tools("Cache") / "emscripten/cache"),
        )
        compiler = [tools("Python") / "python.exe", sdk / "emscripten/em++.py"]
        disassembler = sdk / "bin/wasm-dis.exe"
    else:
        compiler = ["em++"]
        disassembler = "wasm-dis"

    def run(*cmd):
        subprocess.run(cmd, cwd=out, env=env, timeout=600, check=True)

    refc = args.refc.resolve(strict=True)
    dll = args.dll.resolve(strict=True)
    native = args.native.resolve(strict=True)
    report("Arrays.dll", dll)
    report("x64 CoreLib", native)
    run(*compiler, "--version")
    run(node, "--version")
    run(refc, dll, native, "x64.cpp", *ENTRY)
    rejected = subprocess.run([refc, dll, native, "wrong.cpp", *ENTRY, "wasm32"], cwd=out,
                              env=env, capture_output=True, text=True, timeout=60)
    if (rejected.returncode != 1 or rejected.stderr.strip() != "CoreLib mismatch"
            or (out / "wrong.cpp").exists()):
        raise ValueError(f"x64 DLL refusal mismatch: {rejected.returncode}, {rejected.stderr}")
    print("Native generator refused win-x64 CoreLib for Wasm32", flush=True)

    def build(name, source, corelib, flags, *extra):
        run(*compiler, "-std=c++17", "-fexceptions", "-g2", "-Wall", "-Wextra", "-Werror",
            "-I", ROOT / "src", "-I", ROOT / "tools/aot/refs", *flags,
            "-sENVIRONMENT=node", "-sALLOW_MEMORY_GROWTH", "-sSTACK_SIZE=1048576",
            "-sNODERAWFS=1", *(ROOT / path for path in SOURCES),
            source, "-o", name + ".js")
        # NODERAWFS reads the original inputs, keeping DLLs out of the linked artifact.
        run(node, name + ".js", dll.as_posix(), corelib.as_posix(), *extra)
        report(name + ".wasm", out / (name + ".wasm"))

    build("reject", "x64.cpp", native, ["-O0"], "--reject-x64")
    if not args.wasm32:
        print("Refusal only. Wasm32 reference execution NOT_RUN.")
        return

    wasm32 = args.wasm32.resolve(strict=True)
    report("Wasm32 CoreLib", wasm32)
    run(refc, dll, wasm32, "arrays.cpp", *ENTRY, "wasm32")
    for name, flags in (("count", ["-O0", "-fno-inline"]), ("final", ["-O2"])):
        build(name, "arrays.cpp", wasm32, flags)
        run(disassembler, name + ".wasm", "-o", name + ".wat")
        wat = (out / (name + ".wat")).read_text(encoding="utf-8")
        entries = re.findall(r"^ \(func \$novaclr::aot::refs::method_(\d+)", wat, re.MULTILINE)
        verify_listing(wat, name == "count")
        print(name, "generated method symbols retained:", entries, flush=True)


if __name__ == "__main__":
    main()
