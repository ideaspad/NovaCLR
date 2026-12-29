"""MSVC x64: python prepare.py RELEASE_BUILD NEW_OUTPUT

Requires the existing NOVACLR_DHE_TESTS Release build, .NET SDK 10, cl and
link. Generates three real assemblies and compiles only the BM-402 consumers.
Nonzero exit leaves the partial directory for diagnosis.
"""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import shutil
import subprocess
import time


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SCENARIOS = {"base": -1, "cold": 99, "hot": 0}


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def run(folder, *args):
    start = time.perf_counter_ns()
    subprocess.run(args, cwd=folder, check=True, timeout=240)
    return time.perf_counter_ns() - start


def generate(out, compiler):
    # Force AnyCPU even under the MSVC shell's inherited Platform=x64.
    records = {}
    for name, changed in SCENARIOS.items():
        folder = out / name
        folder.mkdir()
        project = ROOT / "docs/examples/DheStudy/Variant/Rules.csproj"
        shutil.copyfile(project, folder / project.name)
        methods = [
            f"    public static int M{i}(int x) => ((x + {i + 2}) * "
            f"{5 if i == changed else 3}) ^ 31;"
            for i in range(100)
        ]
        (folder / "Rules.cs").write_text(
            "public static class Rules\n{\n" + "\n".join(methods) + "\n}\n", encoding="utf-8",
        )
        build = run(folder, "dotnet", "build", "-c", "Release", "-v:q",
                    "-p:NuGetAudit=false", "-p:Platform=AnyCPU", "--disable-build-servers")
        dll = folder / "Rules.dll"
        shutil.copyfile(folder / "bin/Release/net10.0/Rules.dll", dll)
        emission = run(folder, compiler, dll, "entries.cpp", "native")
        records[name] = {
            "changed": changed, "managed_build_ns": build, "aot_emit_ns": emission,
            "dll_bytes": dll.stat().st_size, "dll_sha256": digest(dll),
            "source_sha256": digest(folder / "Rules.cs"),
            "entries_sha256": digest(folder / "entries.cpp"),
        }
    return records


def build_native(out, build, config):
    folder = out / config
    folder.mkdir()
    flags = ["/nologo", "/std:c++17", "/MD", "/EHsc", "/utf-8", "/W4", "/WX",
             "/O2", "/DNDEBUG", "/I", ROOT / "src", "/I", ROOT / "tools"]
    flags += ["/Ob0", "/DBM_DIAGNOSTIC"] if config == "count" else ["/Ob2", "/GL"]
    sources = [HERE / "runner.cpp", ROOT / "tools/dhe/analyze.cpp",
               ROOT / "src/vm/routing/session.cpp"]
    shared = run(folder, "cl", *flags, "/c", *sources)
    result = {"shared_compile_ns": shared}
    for name in SCENARIOS:
        exe = folder / (name + ".exe")
        elapsed = run(folder, "cl", *flags, out / name / "entries.cpp",
                      "runner.obj", "analyze.obj", "session.obj",
                      build / "tools/aot/novaclr_aot_bridge.lib", build / "novaclr.lib",
                      "/Fe" + exe.name, "/link", "/LTCG", "/OPT:NOICF")
        result[name] = {"entry_compile_link_ns": elapsed, "exe_sha256": digest(exe),
                        "exe_bytes": exe.stat().st_size}
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("release_build", type=Path)
    parser.add_argument("new_output", type=Path)
    args = parser.parse_args()
    build = args.release_build.resolve()
    out = args.new_output.resolve()
    out.mkdir()
    compiler = build / "tools/aot/novaclr_aotc.exe"
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    if "CMAKE_BUILD_TYPE:STRING=Release" not in cache:
        raise RuntimeError("Requires a Release build")
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=out, text=True, timeout=30).strip()
    if not sdk.startswith("10."):
        raise RuntimeError("Requires .NET SDK 10")
    record = {
        "sdk": sdk, "compiler_sha256": digest(compiler),
        "revision": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT,
                                            text=True, timeout=30).strip(),
        "libraries": {p.name: digest(p) for p in
                      (build / "novaclr.lib", build / "tools/aot/novaclr_aot_bridge.lib")},
        "variants": generate(out, compiler),
        "sources": {str(p.relative_to(ROOT)): digest(p) for p in
                    (Path(__file__).resolve(), HERE / "runner.cpp", ROOT / "tools/dhe/analyze.cpp",
                     ROOT / "src/vm/routing/session.cpp")},
    }
    for config in ("count", "release"):
        record[config] = build_native(out, build, config)
    (out / "build.json").write_text(json.dumps(record, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
