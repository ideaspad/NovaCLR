"""Run from x64 Developer PowerShell: python -B tests/compat/numeric/verify.py.

Requires the .NET 10 SDK and MSVC. Nonzero exit on any failure. Only the
reference process uses .NET, and only to generate independent expected values.
This standalone build checks the 11 remaining native operations. The CMake
compat_numeric_test plus tools/compat/coverage/replay.py --suite numeric verifies
all 17 operations, including the six migrated CoreLib operations.
Add --packs "$env:ProgramFiles/dotnet/packs" to also check the same vectors
with the installed 10.0.14 Emscripten 3.1.56 packs and Node.
"""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]


def check_wasm(work, packs, vectors):
    def tools(part):
        return packs / f"Microsoft.NET.Runtime.Emscripten.3.1.56.{part}.win-x64" / "10.0.14/tools"

    node = shutil.which("node")
    if not node:
        raise RuntimeError("Node is required for --packs")
    sdk = tools("Sdk")
    env = os.environ.copy()
    env.update(DOTNET_EMSCRIPTEN_LLVM_ROOT=str(sdk / "bin"),
               DOTNET_EMSCRIPTEN_BINARYEN_ROOT=str(sdk),
               DOTNET_EMSCRIPTEN_NODE_JS=node,
               EM_CACHE=str(tools("Cache") / "emscripten/cache"))
    subprocess.run([node, "--version"], cwd=work, check=True, timeout=30)
    subprocess.run([tools("Python") / "python.exe", sdk / "emscripten/em++.py",
                    "-std=c++17", "-fexceptions", "-Wall", "-Wextra", "-Werror", "-O2",
                    "-I", ROOT / "src", "-sENVIRONMENT=node", "-sALLOW_MEMORY_GROWTH",
                    "--embed-file", f"{vectors}@/vectors.txt", HERE / "integer_test.cpp",
                    "-o", "check.js"], cwd=work, env=env, check=True, timeout=300)
    subprocess.run([node, "check.js", "/vectors.txt"], cwd=work, env=env, check=True, timeout=90)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--packs", type=Path, help="Installed .NET packs directory for Wasm32")
    args = parser.parse_args()
    work = Path(tempfile.mkdtemp(prefix="novaclr-integer-"))

    def run(*args, expected=0):
        result = subprocess.run(args, cwd=work, timeout=180, check=False)
        if result.returncode != expected:
            raise RuntimeError(f"{args[0]} returned {result.returncode}, expected {expected}")

    try:
        for name in ("Reference.csproj", "Program.cs"):
            shutil.copyfile(HERE / name, work / name)
        run("dotnet", "--version")
        run("dotnet", "build", "Reference.csproj", "-c", "Release", "--nologo", "-p:Platform=AnyCPU")
        vectors = work / "vectors.txt"
        run("dotnet", "bin/Release/net10.0/Reference.dll", vectors)
        print("Reference vectors SHA-256", hashlib.sha256(vectors.read_bytes()).hexdigest(), flush=True)
        for config, options in (("Debug", ["/Od", "/RTC1"]), ("Release", ["/O2", "/DNDEBUG"])):
            exe = work / f"integer-{config}.exe"
            run("cl", "/std:c++17", "/W4", "/WX", "/EHsc", "/utf-8", *options,
                f"/I{ROOT / 'src'}", HERE / "integer_test.cpp", f"/Fe:{exe}")
            run(exe)
            run(exe, vectors)
        # Reject a wrong exception even when the numerical field is identical.
        bad = work / "wrong-exception.txt"
        bad.write_bytes(vectors.read_bytes().replace(b"System.ArgumentOutOfRangeException",
                                                     b"System.ArgumentException", 1))
        print("Expect mismatch in the first negative Int32.Log2 row", flush=True)
        run(exe, bad, expected=1)
        run(exe, vectors)
        if args.packs:
            check_wasm(work, args.packs.resolve(), vectors)
    except BaseException:
        print("Retained failed build in", work, flush=True)
        raise
    shutil.rmtree(work)


if __name__ == "__main__":
    main()
