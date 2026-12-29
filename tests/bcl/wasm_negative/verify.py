"""TASK-008 independent x64 and Wasm32 CoreLib refusals. See README.txt."""

import argparse
import hashlib
import os
from pathlib import Path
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
    "tests/bcl/wasm_negative/corelib_negative.cpp",
)


def report(path):
    print(path.name, path.stat().st_size, hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("native", type=Path, help="Microsoft.NETCore.App 10.0.10 win-x64 implementation")
    parser.add_argument("wasm32", type=Path, help="dotnet-experimental NativeAOT Wasm32 implementation")
    parser.add_argument("out", type=Path, help="new output directory")
    parser.add_argument("--packs", type=Path, help="installed dotnet packs directory")
    args = parser.parse_args()
    native = args.native.resolve(strict=True)
    wasm32 = args.wasm32.resolve(strict=True)
    out = args.out.resolve()
    out.mkdir(parents=True)
    node = shutil.which("node")
    if not node:
        parser.error("node is required")
    env = os.environ.copy()

    def run(*cmd, environment=None):
        subprocess.run(cmd, cwd=out, env=environment, timeout=600, check=True)

    report(native)
    report(wasm32)
    shutil.copyfile(ROOT / "tests/aot/refs/Arrays.cs", out / "Arrays.cs")
    shutil.copyfile(ROOT / "tests/aot/Scalar.csproj", out / "Arrays.csproj")
    run("dotnet", "--version")
    run("dotnet", "build", "Arrays.csproj", "-c", "Release", "--nologo",
        "-p:Platform=AnyCPU", "-p:NuGetAudit=false",
        environment={key: value for key, value in env.items() if key.upper() != "LIB"})
    arrays = out / "bin/Release/net10.0/Arrays.dll"
    report(arrays)
    sources = [ROOT / path for path in SOURCES]
    run("cl.exe", "/std:c++17", "/EHsc", "/W4", "/WX", "/O2", "/utf-8",
        f"/I{ROOT / 'src'}", *sources, "/Fenegative.exe")
    report(out / "negative.exe")
    run(out / "negative.exe", native, wasm32, arrays)

    if args.packs:
        def tools(part):
            pack = f"Microsoft.NET.Runtime.Emscripten.3.1.56.{part}.win-x64"
            return args.packs.resolve() / pack / "10.0.14/tools"

        sdk = tools("Sdk")
        env.update(DOTNET_EMSCRIPTEN_LLVM_ROOT=str(sdk / "bin"),
                   DOTNET_EMSCRIPTEN_BINARYEN_ROOT=str(sdk),
                   DOTNET_EMSCRIPTEN_NODE_JS=node,
                   EM_CACHE=str(tools("Cache") / "emscripten/cache"))
        compiler = [tools("Python") / "python.exe", sdk / "emscripten/em++.py"]
    else:
        compiler = ["em++"]
    run(node, "--version")
    run(*compiler, "--version", environment=env)
    run(*compiler, "-std=c++17", "-O2", "-fexceptions", "-Wall", "-Wextra", "-Werror",
        "-sENVIRONMENT=node", "-sNODERAWFS=1", "-sALLOW_MEMORY_GROWTH", "-sSTACK_SIZE=1048576",
        "-I", ROOT / "src", *sources, "-o", "negative.js", environment=env)
    report(out / "negative.wasm")
    run(node, "negative.js", native.as_posix(), wasm32.as_posix(), arrays.as_posix())


if __name__ == "__main__":
    main()
