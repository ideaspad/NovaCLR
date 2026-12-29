"""Build both Wasm variants from a trusted DLL using a native novaclr_aotc.
See docs/tasks/008-aot.md for prerequisites. Nonzero exit on any failure.
"""

import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]
SOURCES = [
    "src/base/sha256.cpp",
    "src/metadata/assembly_refs.cpp",
    "src/metadata/image.cpp",
    "src/metadata/method_identity.cpp",
    "src/metadata/pe.cpp",
    "src/metadata/signature.cpp",
    "src/metadata/tables.cpp",
    "src/ir/program.cpp",
    "src/interp/execute.cpp",
    "src/aot/bridge.cpp",
    "tests/aot/bridge_test.cpp",
]


def verify_module(source, wat, js):
    """Audit the named Binaryen listing produced by the paired -g2 build."""
    blocks = wat.split("\n (func ")[1:]
    elements = "\n".join(line for line in wat.splitlines() if line.startswith(" (elem "))

    def function(prefix):
        found = [block for block in blocks if block.startswith(prefix)]
        if len(found) != 1:
            raise ValueError(f"missing or ambiguous function {prefix}")
        return found[0]

    entries = re.findall(r"static int32_t entry_(\d+)\(.*?\{(.*?)\n\}", source, re.DOTALL)
    if not entries or "(call $novaclr::aot::entry_" in wat:
        raise ValueError("missing entries or direct business edge")
    for token, body in entries:
        name = f"$novaclr::aot::entry_{token}\\28"
        block = function(name)
        if elements.count(name) != 1 or not re.search(
                r"\(param \$\d+ i32\) \(result i32\)$", block.splitlines()[0]):
            raise ValueError(f"{token}: missing table slot or wrong bridge type")
        if body.count("f.call(") != block.count("(call $novaclr::interp::Frame::call"):
            raise ValueError(f"{token}: lost Frame::call")
    frame = function("$novaclr::interp::Frame::call")
    enter = function("$novaclr::interp::Execution::enter")
    if "(call $novaclr::interp::Execution::enter" not in frame or "(call $invoke_ii\n" not in enter:
        raise ValueError("missing frame dispatch or Emscripten exception bridge")
    if not re.search(r"function invoke_ii\([^}]*return getWasmTableEntry\(index\)\(a1\)", js):
        raise ValueError("missing Emscripten table dispatch")
    print("Wasm table:", len(entries), "i32 -> i32 slots, frame dispatch retained")


def toolchain(packs, version):
    env = os.environ.copy()
    node = shutil.which("node")
    if not node:
        raise FileNotFoundError("node required")
    if packs:
        def tools(part):
            pack = f"Microsoft.NET.Runtime.Emscripten.3.1.56.{part}.win-x64"
            return packs.resolve() / pack / version / "tools"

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
    return env, node, compiler, disassembler


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("compiler", type=Path)
    parser.add_argument("dll", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--packs", type=Path, help="Installed .NET SDK packs directory")
    parser.add_argument("--version", default="10.0.14")
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(exist_ok=True, parents=True)
    try:
        env, node, compiler, disassembler = toolchain(args.packs, args.version)
    except FileNotFoundError as error:
        parser.error(str(error))

    def run(*cmd):
        subprocess.run(cmd, check=True, cwd=out, env=env, timeout=600)

    run(*compiler, "--version")
    run(node, "--version")
    dll = args.dll.resolve()
    run(args.compiler.resolve(), dll, "generated.cpp", "wasm32")
    for name, flags in (("count", ["-O0", "-fno-inline"]), ("final", ["-O2"])):
        run(*compiler, "-std=c++17", "-fexceptions", "-g2", "-Wall", "-Wextra",
            "-Werror", "-I", ROOT / "src", *flags, "-sENVIRONMENT=node",
            "-sALLOW_MEMORY_GROWTH", "--embed-file", f"{dll}@/Scalar.dll",
            *(ROOT / path for path in SOURCES), "generated.cpp", "-o", name + ".js")
        run(node, name + ".js", "/Scalar.dll")
        wasm = out / (name + ".wasm")
        run(disassembler, wasm, "-o", name + ".wat")
        verify_module((out / "generated.cpp").read_text(encoding="utf-8"),
                      (out / (name + ".wat")).read_text(encoding="utf-8"),
                      (out / (name + ".js")).read_text(encoding="utf-8"))
        data = wasm.read_bytes()
        print(name, "bytes", len(data), "sha256", hashlib.sha256(data).hexdigest())


if __name__ == "__main__":
    main()
