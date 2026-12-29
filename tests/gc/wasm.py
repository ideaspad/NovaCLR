"""Compile the GC tests for wasm32 and verify the actual Node test results."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path, help="New output directory")
    parser.add_argument("--packs", type=Path, help="Optional installed .NET SDK packs")
    parser.add_argument("--version", default="10.0.14")
    parser.add_argument("--pins", action="store_true",
                        help="Also compare Wasm32 array and string pins to a .NET 10 reference")
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    node = shutil.which("node")
    if not node:
        parser.error("node required")
    env = os.environ.copy()
    compiler = ["em++"]
    if args.packs:
        def tools(part):
            name = f"Microsoft.NET.Runtime.Emscripten.3.1.56.{part}.win-x64"
            return args.packs.resolve() / name / args.version / "tools"

        sdk = tools("Sdk")
        compiler = [tools("Python") / "python.exe", sdk / "emscripten/em++.py"]
        env.update(DOTNET_EMSCRIPTEN_LLVM_ROOT=str(sdk / "bin"),
                   DOTNET_EMSCRIPTEN_BINARYEN_ROOT=str(sdk),
                   DOTNET_EMSCRIPTEN_NODE_JS=node,
                   EM_CACHE=str(tools("Cache") / "emscripten/cache"))

    def run(*cmd):
        subprocess.run(cmd, cwd=out, env=env, check=True, timeout=300)

    run(*compiler, "--version")
    run(node, "--version")
    for optimization in ("-O0", "-O2"):
        flags = ["-std=c++17", "-Wall", "-Wextra", "-Werror", "-fexceptions",
                 "-I", ROOT / "src", optimization]
        obj = "heap" + optimization + ".o"
        run(*compiler, *flags, "-c", ROOT / "src/gc/heap.cpp", "-o", obj)
        sources = [ROOT / "tests/gc" / f"{name}.cpp" for name in ("slot_test", "heap_test")]
        pins = ROOT / "tests/compat/gc_lifetime"
        if args.pins:
            sources.extend([pins / "primitive_pins.cpp", pins / "string_pins.cpp"])
        for source in sources:
            name = source.stem
            target = name + optimization
            run(*compiler, *flags, "-sENVIRONMENT=node", "-sALLOW_MEMORY_GROWTH",
                source, obj, "-o", target + ".js")
            if source.parent == pins:
                run(sys.executable, "-B", pins / f"verify_{name}.py", "--wasm", out / (target + ".js"))
            else:
                run(node, target + ".js")
            content = (out / (target + ".wasm")).read_bytes()
            print(target, len(content), "bytes sha256", hashlib.sha256(content).hexdigest(),
                  flush=True)


if __name__ == "__main__":
    main()
