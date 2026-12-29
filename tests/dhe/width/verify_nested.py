"""Reproduce the nested TASK-052 round trip after building the Release x64 tools.

  python -B tests/dhe/width/verify_nested.py prepare OUT/inputs
  python -B tests/dhe/width/verify_nested.py native OUT/inputs BUILD/tools/aot BUILD/novaclr.lib OUT/x64
  python -B tests/dhe/width/verify_nested.py wasm32 OUT/inputs BUILD/tools/aot OUT/wasm
  python -B tests/dhe/width/verify_nested.py compare OUT/inputs OUT/x64 OUT/wasm

Use new output directories, Python 3.11+, SDK 10.0.403, .NET 10.0.14 and
the matching Emscripten 3.1.56 packs, Node and an MSVC x64 developer shell.
The two runs are independent after prepare. Compare checks the archived
artifacts and rows without launching a VM or trusting a pass count.
"""

import argparse
from collections import Counter
import json
from pathlib import Path
import re
import shutil

import nested_backend as backend
from nested_backend import HERE, ROOT, MODES
from nested_checks import VARIANTS, check_reference, digest, inputs, summarize

PROJECT = ROOT / "docs/examples/DheStudy/Variant/Rules.csproj"


def write_json(path, data):
    path.write_text(json.dumps(data, sort_keys=True, indent=2) + "\n", encoding="utf-8")


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


def files(folder):
    return [folder / v / "out/Rules.dll" for v in VARIANTS] + [folder / "inputs.txt"]


def template(variant):
    return HERE / ("NestedOracle.cs.in" if variant == "ORACLE" else "NestedRules.cs.in")


def manifest(folder):
    check_reference(folder)
    paths = [*files(folder), folder / "reference.txt", folder / "ORACLE/out/Rules.dll",
             folder / "ORACLE/out/Rules.runtimeconfig.json", folder / "ORACLE/out/Rules.deps.json"]
    for variant in (*VARIANTS, "ORACLE"):
        for source, name in ((template(variant), "Rules.cs"), (PROJECT, "Rules.csproj")):
            copy = folder / variant / name
            if digest(source) != digest(copy):
                raise ValueError(("fixture source drift", copy))
            paths.append(copy)
    return {p.relative_to(folder).as_posix(): digest(p) for p in paths}


def sdk(folder):
    run = backend.runner(folder)
    if run("dotnet", "--version").strip() != "10.0.403":
        raise ValueError("expected .NET SDK 10.0.403")
    return run


def reference(folder, run):
    data = folder / "inputs.txt"
    data.write_text("".join(f"{p}\n" for p in inputs()), encoding="ascii")
    oracle = folder / "ORACLE/out/Rules.dll"
    rows = run("dotnet", "--fx-version", "10.0.14", oracle, data, *files(folder)[:-1])
    (folder / "reference.txt").write_text(rows, encoding="ascii")
    write_json(folder / "inputs.json", manifest(folder))
    print("reference PASS", len(rows.splitlines()), digest(folder / "inputs.json"))


def prepare(folder):
    folder.mkdir(parents=True)
    run = sdk(folder)
    for variant in (*VARIANTS, "ORACLE"):
        child = folder / variant
        child.mkdir()
        project = child / "Rules.csproj"
        shutil.copyfile(PROJECT, project)
        shutil.copyfile(template(variant), child / "Rules.cs")
        options = ["-p:OutputType=Exe"] if variant == "ORACLE" else []
        run("dotnet", "build", project, "-c", "Release", "-m:1", "--disable-build-servers",
            "-p:NuGetAudit=false", "-p:Platform=AnyCPU", "-p:Variant=" + variant,
            "-o", child / "out", "-v:q", *options)
    reference(folder, run)


def check_inputs(folder):
    if read_json(folder / "inputs.json") != manifest(folder):
        raise ValueError("fixture digest mismatch")
    return digest(folder / "inputs.json")


def source_digests():
    paths = [HERE / name for name in ("nested.cpp", "nested_backend.py", "nested_checks.py",
                                      "verify_nested.py", "verify_width.py")]
    paths += list(backend.COMMON)
    paths += [ROOT / name for name in backend.wasm.SOURCES if name != "tests/aot/bridge_test.cpp"]
    paths += [ROOT / name for name in ("src/interp/execute.h", "src/interp/wide.h",
                                      "src/interp/arithmetic.h", "tools/aot/emit.cpp",
                                      "tests/dhe/legacy/generate.py", "tests/dhe/legacy/verify.py",
                                      "tests/aot/verify_x64.py", "tests/aot/wasm.py")]
    return {p.relative_to(ROOT).as_posix(): digest(p) for p in paths}


def report(target, out, fixture_id, tools):
    required = {"novaclr_aotc.exe"}
    if target == "native":
        required.update(("novaclr.lib", "novaclr_aot_bridge.lib"))
    if set(tools) != required or any(not re.fullmatch("[0-9a-f]{64}", h) for h in tools.values()):
        raise ValueError("missing build inputs")
    modes, artifacts = summarize(target, out)
    return {"target": target, "inputs": fixture_id, "tools": tools, "sources": source_digests(),
            "modes": modes, "artifacts": artifacts}


def run(target, folder, tools, out, library=None):
    fixture_id = check_inputs(folder)
    out.mkdir(parents=True)
    paths = files(folder)
    emitter = tools / "novaclr_aotc.exe"
    hashes = {"novaclr_aotc.exe": digest(emitter)}
    backend.emit(emitter, paths, target, out)
    if target == "native":
        hashes["novaclr.lib"] = digest(library)
        hashes["novaclr_aot_bridge.lib"] = digest(tools / "novaclr_aot_bridge.lib")
        backend.native(tools, library, paths, out)
    else:
        backend.wasm32(paths, out)
    if check_inputs(folder) != fixture_id:
        raise ValueError("inputs changed during run")
    summary = report(target, out, fixture_id, hashes)
    write_json(out / "summary.json", summary)
    for name, mode in summary["modes"].items():
        print(target, name, "PASS", mode["rows"], "rows", mode["limits"], "limit checks")
    print("summary", digest(out / "summary.json"))


def compare(folder, native, wasm32):
    fixture_id = check_inputs(folder)
    compilers = set()
    for target, out in (("native", native), ("wasm32", wasm32)):
        saved = read_json(out / "summary.json")
        if saved != report(target, out, fixture_id, saved["tools"]):
            raise ValueError(("summary mismatch", target))
        compilers.add(saved["tools"]["novaclr_aotc.exe"])
    if len(compilers) != 1:
        raise ValueError("different AOT generators")
    for mode in MODES:
        x64 = (native / (mode + ".cpp")).read_text(encoding="utf-8")
        wasm = (wasm32 / (mode + ".cpp")).read_text(encoding="utf-8")
        if x64.count('"x64-windows", 64') != 1 or x64.replace(
                '"x64-windows", 64', '"wasm32-emscripten", 32') != wasm:
            raise ValueError(("target-specific lowering", mode))
        left = (native / (mode + ".txt")).read_text(encoding="ascii").splitlines()
        right = (wasm32 / (mode + ".txt")).read_text(encoding="ascii").splitlines()
        differences = Counter()
        for a, b in zip(left[1:], right[1:], strict=True):
            x, y = a.split(), b.split()
            if x[:2] != y[:2]:
                raise ValueError("cycle or input mismatch")
            if x[2] != y[2]:
                differences["status"] += 1
            elif x[4] != y[4]:
                differences["exception"] += 1
            elif x[3] != y[3]:
                differences["value"] += 1
            elif x[5:8] != y[5:8]:
                differences["failure site"] += 1
            elif x[8:] != y[8:]:
                raise ValueError("unexplained route difference")
            else:
                differences["equal"] += 1
        print(mode, dict(differences))
    print("paired replay PASS", fixture_id)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    for name, fields in (("prepare", "folder"), ("native", "folder tools library out"),
                         ("wasm32", "folder tools out"), ("compare", "folder native wasm32")):
        item = commands.add_parser(name)
        for field in fields.split():
            item.add_argument(field, type=Path)
    args = vars(parser.parse_args())
    command = args.pop("command")
    paths = {key: path.resolve() for key, path in args.items()}
    if command == "prepare":
        prepare(**paths)
    elif command == "compare":
        compare(**paths)
    else:
        run(command, **paths)


if __name__ == "__main__":
    main()
