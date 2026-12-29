"""Build web-only TASK-008 fixtures. See EVIDENCE.txt for usage."""

import argparse
import hashlib
import os
from pathlib import Path
import runpy
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
WASM = runpy.run_path(str(HERE.parent / "wasm.py"))


def build(args):
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    node = shutil.which("node")
    if not node:
        raise RuntimeError("Emscripten requires a build-time Node executable")

    def tools(part):
        pack = f"Microsoft.NET.Runtime.Emscripten.3.1.56.{part}.win-x64"
        return args.packs.resolve() / pack / args.version / "tools"

    sdk = tools("Sdk")
    env.update(DOTNET_EMSCRIPTEN_LLVM_ROOT=str(sdk / "bin"),
               DOTNET_EMSCRIPTEN_BINARYEN_ROOT=str(sdk),
               DOTNET_EMSCRIPTEN_NODE_JS=node,
               EM_CACHE=str(tools("Cache") / "emscripten/cache"))
    compiler = [tools("Python") / "python.exe", sdk / "emscripten/em++.py"]

    def run(*command):
        subprocess.run(command, check=True, cwd=out, env=env, timeout=600)

    dll = args.dll.resolve()
    print("Scalar.dll", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    run(*compiler, "--version")
    run(args.compiler.resolve(), dll, "generated.cpp", "wasm32")
    sources = [WASM["ROOT"] / name for name in WASM["SOURCES"]]
    for name, flags in (("count", ["-O0", "-fno-inline"]), ("final", ["-O2"])):
        run(*compiler, "-std=c++17", "-fexceptions", "-g2", "-Wall", "-Wextra",
            "-Werror", "-I", WASM["ROOT"] / "src", *flags, "-sENVIRONMENT=web",
            "-sALLOW_MEMORY_GROWTH", "-sMODULARIZE", "-sEXPORT_NAME=loadNova",
            "-sINVOKE_RUN=0", "-sEXIT_RUNTIME=1", "-sEXPORTED_RUNTIME_METHODS=callMain",
            "--embed-file", f"{dll}@/Scalar.dll", *sources, "generated.cpp", "-o", name + ".js")
        wasm = out / (name + ".wasm")
        run(sdk / "bin/wasm-dis.exe", wasm, "-o", name + ".wat")
        print(name, wasm.stat().st_size, hashlib.sha256(wasm.read_bytes()).hexdigest(), flush=True)
        WASM["verify_module"]((out / "generated.cpp").read_text(encoding="utf-8"),
                              (out / (name + ".wat")).read_text(encoding="utf-8"),
                              (out / (name + ".js")).read_text(encoding="utf-8"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("compiler", type=Path)
    parser.add_argument("dll", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--packs", type=Path, required=True)
    parser.add_argument("--version", default="10.0.14")
    build(parser.parse_args())
