"""Build the kernel twice, then check a new AnyCPU image and native component layouts.

Run from an x64 MSVC developer shell with Ninja, CMake, Python 3.11+, Node 22+
and the Emscripten packs used by verify_wasm.py. Supply the .NET 10.0.403 SDK
and .NET 10.0.14 x64/x86 runtimes. Example (one line):

python -B tests/kernel/targets/verify_target_layout.py --packs <dotnet/packs>
    --dotnet <x64-sdk/dotnet.exe> --dotnet-x86 <x86/dotnet.exe>
    --configuration Release --out <new-external-directory>

The scalar entry uses the public API on both targets. The object and descriptor
checks are private C++ component tests. The x86 oracle covers shared field
shapes only, not a Wasm32 framework grant. A missing tool, a refused layout or
a mismatched result is a failure. Logs remain in the output directory.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE))
from verify_wasm import configure, digest, executable


def source_hash():
    manifest = hashlib.sha256()
    files = [ROOT / "CMakeLists.txt", HERE / "WidthFixture.cs", HERE / "target_layout.cpp",
             HERE / "verify_target_layout.py", HERE / "verify_wasm.py"]
    for directory in ("src", "include", "cmake"):
        files.extend(p for p in (ROOT / directory).rglob("*") if p.is_file())
    for path in sorted(files):
        name = path.relative_to(ROOT).as_posix()
        manifest.update(f"{digest(path.read_bytes())}  {name}\n".encode("utf-8"))
    return manifest.hexdigest()


def run(out, env, name, *args, timeout=180):
    log = out / (name + ".log")
    with log.open("wb") as stream:
        result = subprocess.run(args, cwd=out, env=env, stdout=stream, stderr=subprocess.STDOUT,
                                timeout=timeout, check=False)
    text = log.read_text(encoding="utf-8", errors="replace").strip()
    if result.returncode:
        raise RuntimeError(f"{log.name} exit {result.returncode}\n{text[-1200:]}")
    return text


def reference(out, env, dotnet, x86):
    csc = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    ref = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    run(out, env, "fixture", dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
        "-target:exe", "-platform:anycpu", "-deterministic+", "-out:WidthFixture.dll", "-optimize+",
        f"-r:{ref / 'System.Runtime.dll'}", f"-r:{ref / 'System.Console.dll'}", HERE / "WidthFixture.cs")
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    (out / "WidthFixture.runtimeconfig.json").write_text(json.dumps(config) + "\n", encoding="utf-8")
    expected = {}
    for name, runtime, pointer in (("x64", dotnet, 8), ("x86", x86, 4)):
        rows = run(out, env, "reference-" + name, runtime, "WidthFixture.dll").splitlines()
        if (len(rows) != 3 or rows[0] != "scalar 22 2147483646" or
                not rows[1].startswith(f"twin {pointer} ") or not rows[2].startswith(f"leaf {pointer} ")):
            raise ValueError(f"Unexpected {name} reference: {rows}")
        expected[name] = rows
    return expected


def verify_target(out, env, name, configuration, expected, all_expected=None, fx_dir=None, toolchain=None):
    wasm = toolchain is not None
    folder = out / name
    flags = []
    if wasm:
        em, python, node = toolchain
        flags.append(f"-DCMAKE_TOOLCHAIN_FILE={em / 'cmake/Modules/Platform/Emscripten.cmake'}")
    run(out, env, name + "-configure", "cmake", "-S", ROOT, "-B", folder, "-G", "Ninja",
        "-DBUILD_TESTING=OFF", f"-DCMAKE_BUILD_TYPE={configuration}", *flags)
    run(out, env, name + "-build", "cmake", "--build", folder, "--target", "novaclr",
        "--parallel", "1", timeout=1800)
    source = HERE / "target_layout.cpp"
    if wasm:
        library = folder / "libnovaclr.a"
        command = [node, "target_layout.js"]
        outputs = [out / "target_layout.wasm", out / "target_layout.js"]
        opt = "-O1" if configuration == "Release" else "-O0"
        run(out, env, name + "-link", python, "-B", em / "em++.py", "-std=c++17", opt,
            "-fwasm-exceptions", "-Wall", "-Wextra", "-Werror", "-I", ROOT / "src", "-I",
            ROOT / "include", source, library, "--embed-file", "WidthFixture.dll",
            "-sALLOW_MEMORY_GROWTH=1", "-o", "target_layout.js")
    else:
        library = folder / "novaclr.lib"
        outputs = [out / "target_layout.exe"]
        command = [*outputs, str(fx_dir)] if fx_dir else outputs
        options = (["/MD", "/O2"] if configuration == "Release"
                   else ["/MDd", "/Od", "/D_ITERATOR_DEBUG_LEVEL=0"])
        run(out, env, name + "-link", "cl", "/nologo", "/std:c++17", "/EHsc", "/W4", "/WX",
            "/utf-8", *options, "/I", ROOT / "src", "/I", ROOT / "include", source, library,
            "bcrypt.lib", "/Fe:target_layout.exe")

    rows = run(out, env, name + "-result", *command).splitlines()
    if not rows or not rows[0].startswith("proof "):
        raise ValueError(f"{name} missing scalar description")
    proof = [int(word) for word in rows.pop(0).split()[1:]]
    boundary = "clone 2048 4095 4" if wasm else "clone 1024 2047 8"
    meta_rows = []
    if not wasm and fx_dir and all_expected:
        meta_rows = [
            f"meta-x64 {all_expected['x64'][1]}",
            f"meta-x64 {all_expected['x64'][2]}",
            f"meta-x86 {all_expected['x86'][1]}",
            f"meta-x86 {all_expected['x86'][2]}",
        ]
    expected_rows = expected + [boundary] + meta_rows + [
        "PASS scalar descriptor, partial roots, restricted moves and inherited slots"
    ]
    if rows != expected_rows:
        raise ValueError(f"{name} mismatch: {rows}, reference {expected_rows}")
    metadata = {}
    for line in (folder / "CMakeFiles").glob("*/CMakeCXXCompiler.cmake"):
        for key in ("CMAKE_CXX_COMPILER_ID", "CMAKE_CXX_COMPILER_VERSION"):
            for setting in line.read_text(encoding="utf-8").splitlines():
                if setting.startswith(f"set({key} "):
                    metadata[key] = setting.split('"')[1]
    print(name, *rows, sep="\n", flush=True)
    return proof, dict(rows=rows, compiler=metadata, proof_words=len(proof), sha256={
        path.name: digest(path.read_bytes()) for path in [library, *outputs]})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--packs", type=Path, required=True)
    parser.add_argument("--pack-version", default="10.0.16")
    parser.add_argument("--dotnet", default="dotnet")
    parser.add_argument("--dotnet-x86", required=True)
    parser.add_argument("--node", default="node")
    parser.add_argument("--configuration", choices=["Release", "Debug"], default="Release")
    args = parser.parse_args()
    out = args.out.resolve()
    if out.is_relative_to(ROOT):
        parser.error("Use a new output directory outside the checkout")
    out.mkdir(parents=True, exist_ok=False)
    env = os.environ.copy()
    env.update(TEMP=str(out), TMP=str(out), DOTNET_CLI_HOME=str(out), DOTNET_CLI_TELEMETRY_OPTOUT="1",
               DOTNET_NOLOGO="1")
    node = executable(args.node)
    wasm_env, em, python = configure(args.packs.resolve(), args.pack_version, node, out)
    before = source_hash()
    dotnet_exe = executable(args.dotnet)
    fx_dir = dotnet_exe.parent / "shared/Microsoft.NETCore.App/10.0.14"
    expected = reference(out, env, dotnet_exe, executable(args.dotnet_x86))
    report = dict(source_sha256=before, fixture_sha256=digest((out / "WidthFixture.dll").read_bytes()),
                  configuration=args.configuration, reference=expected,
                  node=run(out, env, "node-version", node, "--version"),
                  emscripten=run(out, wasm_env, "emcc-version", python, "-B", em / "em++.py",
                                 "--version").splitlines()[0], targets={})
    failures = []
    proofs = {}
    for name, environment, oracle, fx, tools in (("win-x64", env, "x64", fx_dir, None),
                                                 ("wasm32", wasm_env, "x86", None, (em, python, node))):
        try:
            print("Building", name, args.configuration, flush=True)
            proofs[name], evidence = verify_target(out, environment, name, args.configuration,
                                                    expected[oracle], expected, fx, tools)
            report["targets"][name] = dict(status="pass", oracle=oracle, **evidence)
        except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
            print(error, file=sys.stderr, flush=True)
            report["targets"][name] = dict(status="fail", oracle=oracle)
            failures.append(name)
    if not failures and proofs["win-x64"] + [2, 32, 64] != proofs["wasm32"]:
        failures.append("cross-target scalar description")
    if source_hash() != before:
        failures.append("source changed during run")
    report["failures"] = failures
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    if failures:
        raise SystemExit("Target layout checks failed for " + ", ".join(failures))


if __name__ == "__main__":
    main()
