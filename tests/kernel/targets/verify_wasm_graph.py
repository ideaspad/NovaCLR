"""Recheck the relocated Wasm32 scalar package, using the actual Ninja dependency graph.

First run verify_wasm.py with --negative-fx (no AOT provider). Then run
python -B tests/kernel/targets/verify_wasm_graph.py --packs <dotnet/packs>
    --evidence <verify_wasm.py-output> --out <new-external-directory>
Use the same SDK, source and checkout paths. Requires Ninja and the LLVM tools
in the Emscripten SDK. Failure or incomplete evidence exits nonzero. The
outputs contain normalized project dependencies, no assemblies or addresses.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re
import runpy
import subprocess


ROOT = Path(__file__).resolve().parents[3]
WINDOWS_ONLY = {"src/pal/windows_timer.cpp", "src/threading/timer_producer.cpp"}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(*command, cwd):
    return subprocess.check_output(command, cwd=cwd, text=True, encoding="utf-8", timeout=180)


def check_inputs(root, build, units, sdk, cache):
    database = json.loads((build / "compile_commands.json").read_text(encoding="utf-8"))
    sources = [Path(item["file"]).resolve().relative_to(root).as_posix() for item in database]
    require(sorted(sources) == sorted(units), "unexpected or duplicate production units")
    for entry, unit in zip(database, sources):
        output = (build / "CMakeFiles/novaclr.dir" / (unit + ".o")).resolve(strict=True)
        require(Path(entry["output"]).resolve() == output, f"unexpected object for {unit}")
        for arg in ("-std=c++17", "-Wall", "-Wextra", "-Werror", "-fwasm-exceptions"):
            require(arg in entry["command"].split(), f"{unit} missing {arg}")
    require("no work to do" in run("ninja", "-n", "novaclr", cwd=build),
            "stale object inputs")
    records = run("ninja", "-t", "deps", cwd=build).strip().split("\n\n")
    allowed = [cache / "emscripten/cache/sysroot/include", *(sdk / "lib/clang").glob("*/include")]
    external = tuple(p.resolve().as_posix() + "/" for p in allowed)
    project = root.as_posix() + "/"
    graph = {}
    for block in records:
        head, *lines = block.splitlines()
        match = re.fullmatch(r"CMakeFiles/novaclr.dir/(src/.+\.cpp)\.o: #deps (\d+), "
                             r"deps mtime \d+ \(VALID\)", head)
        require(match and int(match[2]) == len(lines), f"invalid dependency record: {head}")
        unit = match[1]
        require(unit in units and unit not in graph, f"unexpected Ninja unit: {unit}")
        included = set()
        for line in lines:
            name = line.strip()
            if name.startswith(project):
                included.add(name[len(project):])
            else:
                require(name.startswith(external) and "/../" not in name,
                        f"unexpected external dependency for {unit}: {Path(name).name}")
        expected = {unit, *units[unit]}
        require(included == expected, f"{unit}: extra {included - expected}, missing {expected - included}")
        graph[unit] = sorted(included)
    require(set(graph) == set(units), f"missing dependencies: {set(units) - set(graph)}")
    return graph


def check_archive(sdk, build, archive, units):
    binary = sdk / "bin"
    members = run(binary / "llvm-ar.exe", "t", archive, cwd=build).splitlines()
    expected = [Path(unit).name + ".o" for unit in units]
    require(sorted(members) == sorted(expected), "wrong Wasm archive members")
    info = run(binary / "llvm-readobj.exe", "--file-headers", archive, cwd=build)
    require(re.findall(r"^Format: (.*)$", info, re.M) == ["WASM"] * len(expected)
            and re.findall(r"^Arch: (.*)$", info, re.M) == ["wasm32"] * len(expected)
            and re.findall(r"^AddressSize: (.*)$", info, re.M) == ["32bit"] * len(expected),
            "archive contains a different target or address size")
    symbols = run(binary / "llvm-nm.exe", "--extern-only", "--defined-only", "--format=posix",
                  archive, cwd=build)
    external = []
    member = None
    for line in symbols.splitlines():
        if line.endswith(":"):
            member = line[:-1]
        elif line and not line.startswith("_Z"):
            # Emscripten emits a weak exception tag in throwing translation units.
            if line == "__cpp_exception W 0 0":
                continue
            name, kind, *_ = line.split()
            external.append((member, name, kind))
    require(external == [("api.cpp.o", "ncr_query", "T")], f"C symbol mismatch: {external}")
    require(len(set(members)) == len(members), "ambiguous archive member names")
    for unit in units:
        obj = build / "CMakeFiles/novaclr.dir" / (unit + ".o")
        payload = subprocess.check_output([binary / "llvm-ar.exe", "p", archive, obj.name],
                                          cwd=build, timeout=30)
        require(payload == obj.read_bytes(), f"archive differs from compiled object: {unit}")
    return members


def check_install(root, prefix):
    cmake = prefix / "lib/cmake/NovaCLR"
    header = prefix / "include/novaclr/api.h"
    archive = prefix / "lib/libnovaclr.a"
    targets = cmake / "NovaCLRTargets.cmake"
    expected = {header, archive, targets, cmake / "NovaCLRConfig.cmake",
                cmake / "NovaCLRTargets-release.cmake"}
    actual = {p for p in prefix.rglob("*") if p.is_file()}
    require(expected == actual, "relocated SDK file mismatch")
    require(digest(header) == digest(root / "include/novaclr/api.h"), "different public API")
    text = targets.read_text(encoding="utf-8")
    require(re.findall(r"^add_library\((\S+)", text, re.M) == ["NovaCLR::novaclr"],
            "unexpected exported target")
    require(re.findall(r'^\s*INTERFACE_LINK_LIBRARIES "(.+)"', text, re.M)
            == [r"\$<LINK_ONLY:Threads::Threads>"], "unexpected link dependency")
    require(re.findall(r'^\s*INTERFACE_LINK_OPTIONS "(.+)"', text, re.M)
            == ["-fwasm-exceptions"], "Wasm exception contract mismatch")
    return {p.relative_to(prefix).as_posix(): digest(p) for p in sorted(actual)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=ROOT, help="Source used to build this SDK")
    parser.add_argument("--packs", type=Path, required=True)
    parser.add_argument("--evidence", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    root = args.source.resolve(strict=True)
    work = args.evidence.resolve(strict=True)
    out = args.out.resolve()
    if out.is_relative_to(root) or out.is_relative_to(work):
        parser.error("Keep the audit separate from its inputs")
    out.mkdir(parents=True, exist_ok=False)
    build = work / "build"
    prefix = work / "relocated"
    rules = root / "tests/kernel/dependencies/rules.py"
    # The shared header allowlist is maintained by the build owner. Only
    # these two complete translation units are Windows-specific.
    units = runpy.run_path(str(rules))["UNITS"].copy()
    for unit in WINDOWS_ONLY:
        del units[unit]
    summary = json.loads((work / "summary.json").read_text(encoding="utf-8"))
    version = summary["pack"]
    require(summary["target"] == "wasm32" and re.fullmatch(r"\d+\.\d+\.\d+", version),
            "invalid evidence target or SDK version")
    packs = args.packs.resolve(strict=True)
    sdk = packs / "Microsoft.NET.Runtime.Emscripten.3.1.56.Sdk.win-x64" / version / "tools"
    cache = packs / "Microsoft.NET.Runtime.Emscripten.3.1.56.Cache.win-x64" / version / "tools"
    result = (work / "node.log").read_text(encoding="utf-8").strip()
    values = re.fullmatch(r"PASS wasm32 _run_inputs 0,4,10,0,5,6,-2147483648 Statics 112,324,112 "
                          r"bytes (\d+) to (\d+) foreign framework rejections 3", result)
    require(result == summary["result"] and values and 0 < int(values[1]) < int(values[2]),
            "missing public scalar, statics or framework negative controls")
    archive = prefix / "lib/libnovaclr.a"
    require(digest(archive) == digest(build / "libnovaclr.a"), "relocated archive mismatch")
    inputs = {unit: root / unit for unit in units}
    inputs.update(library=archive, header=prefix / "include/novaclr/api.h")
    inputs.update(bridge=work / "bridge.wasm", x64=work / "x64/KernelCases.dll",
                  x86=work / "x86/KernelCases.dll")
    for name in ("runtime.wasm", "runtime.js"):
        inputs[name] = work / name
    for name in ("bridge.c", "consumer.c", "driver.js", "framework_target.c", "verify_wasm.py"):
        inputs[name] = root / "tests/kernel/targets" / name
    for name, path in inputs.items():
        require(digest(path) == summary["sha256"][name], f"hash mismatch: {name}")
    fixture = runpy.run_path(str(inputs["verify_wasm.py"]))
    expected = dict(fixture["WINDOWS"], cases=fixture["CASES"], probe=fixture["PROBE"])
    for name, sha256 in expected.items():
        require(summary["sha256"][name] == sha256, f"unexpected fixture: {name}")
    graph = check_inputs(root, build, units, sdk, cache)
    members = check_archive(sdk, build, archive, units)
    files = check_install(root, prefix)
    data = dict(target="wasm32", units=len(graph), members=members, dependencies=graph,
                files=files, result=result, summary_sha256=digest(work / "summary.json"),
                rules_sha256=digest(rules))
    (out / "graph.json").write_text(json.dumps(data, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(f"PASS Wasm32: {len(graph)} units, {len(members)} objects, {len(files)} package files, ncr_query")


if __name__ == "__main__":
    main()
