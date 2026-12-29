"""Compare normal GCHandle aliases and cross-entry roots with .NET 10."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


SOURCE = Path(__file__).resolve().parent
SDK = "10.0.403"
RUNTIME = "10.0.14"
INPUTS = (0, 1, -1, -(2 ** 31), 2 ** 31 - 1)

MASKS = {
    "Local": 11, "Temporary": 29, "Publish": 13, "Observe": 31, "Replace": 17,
    "Recover": 19, "Released": 23, "AllocEmpty": 37, "Fill": 41, "EmptyAgain": 43,
}


def case(name, mask):
    return "\t".join(["StrongHandles", name, *(str(x ^ mask) for x in INPUTS)])


def run(work, *args, code=0, tiered=None):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    env.update(DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1", DOTNET_CLI_UI_LANGUAGE="en")
    if tiered is not None:
        env["DOTNET_TieredCompilation"] = str(tiered)
    result = subprocess.run(args, cwd=work, env=env, timeout=300, capture_output=True)
    output = result.stdout.decode("utf-8").splitlines()
    errors = result.stderr.decode("utf-8", errors="replace").splitlines()
    if result.returncode != code:
        raise RuntimeError(f"{args[0]} returned {result.returncode}\n" + "\n".join(output + errors))
    return output, errors


def prepare(work):
    versions, _ = run(work, "dotnet", "--list-sdks")
    folders = [Path(row[len(SDK) + 2:-1]) for row in versions if row.startswith(f"{SDK} [")]
    if len(folders) != 1:
        raise ValueError(f"Need SDK {SDK}, found {versions}")
    csc = folders[0] / SDK / "Roslyn/bincore/csc.dll"
    refs = folders[0].parent / "packs/Microsoft.NETCore.App.Ref" / RUNTIME / "ref/net10.0"
    libraries = ("System.Runtime", "System.Console", "System.Collections", "System.Reflection", "System.Linq",
                 "System.Runtime.InteropServices", "System.IO", "System.IO.FileSystem", "System.Runtime.Extensions")
    dll = work / "HandleCases.dll"
    args = ["dotnet", csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-deterministic+",
            "-optimize+", "-debug-", "-warnaserror+"]
    references = [f"-r:{refs / (lib + '.dll')}" for lib in libraries]
    run(work, *args, "-target:exe", f"-out:{dll}", *references, SOURCE / "Cases.cs", SOURCE / "Program.cs")
    mirror = work / "CookieMirror.dll"
    run(work, *args, "-target:library", f"-out:{mirror}", *references, SOURCE / "Cases.cs")
    framework = {"name": "Microsoft.NETCore.App", "version": RUNTIME}
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": framework}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    rows, errors = run(work, "dotnet", "--fx-version", RUNTIME, dll, tiered=1)
    wanted = {case(name, mask) for name, mask in MASKS.items()}
    if len(rows) != len(wanted) or set(rows) != wanted or errors:
        raise ValueError(f"Unexpected .NET observations {wanted ^ set(rows)} {errors}")
    second, errors = run(work, "dotnet", "--fx-version", RUNTIME, dll, tiered=0)
    if second != rows or errors:
        raise ValueError("Reference results changed with tiering disabled")
    names = [row.split("\t")[1] for row in rows]
    if names != list(MASKS):
        raise ValueError("The aliases require the same order across calls")
    cases = work / "cases.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    print(dll.name, "SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    print(f".NET {RUNTIME} matched {len(rows) * len(INPUTS)} reference observations", flush=True)
    return dll, cases, names, mirror


def verify(work, plain, audit, probe):
    dll, cases, names, mirror = prepare(work)
    if plain is None:
        return
    if plain.samefile(audit):
        raise ValueError("Supply separate ordinary and audit hosts")
    expected = [f"PASS StrongHandles::{name} {len(INPUTS)}" for name in names]
    expected.append(f"NovaCLR priority methods={len(names)} rows={len(INPUTS) * len(names)} exceptions=0")
    trace = work / "dispatch.tsv"
    for host, traced in ((plain, False), (audit, True)):
        output, errors = run(work, host, dll, cases, *([trace] if traced else []))
        if output != expected or errors:
            raise ValueError(f"Unexpected output from {host} {output} {errors}")
        print(host.name, "matched", len(names) * len(INPUTS), "results")
    rows = [line.split("\t") for line in trace.read_text(encoding="utf-8").splitlines()]
    if {r[4] for r in rows} != {"StrongHandles::" + name for name in names}:
        raise ValueError("Unexpected audited entry plans")
    # The only managed finalizer writes its count and then its stamp.
    writes = [(entry, token) for caller, _, op, token, entry, _ in rows
              if caller == "Beacon::Finalize" and op == "80"]
    if len(writes) != 4 or len({token for _, token in writes}) != 2:
        raise ValueError(f"Unexpected finalizer writes {writes}")
    if [entry for entry, _ in writes] != ["StrongHandles::Recover"] * 2 + ["StrongHandles::Released"] * 2:
        raise ValueError(f"An alias failed to retain its target until replacement or release {writes}")
    print("Verified collection after replacement and after the last handle was freed")
    if probe is not None:
        output, errors = run(work, probe.resolve(strict=True), dll, mirror)
        expected = ["Verified strong cookies across sibling images, contexts, release, batch and reload"]
        if output != expected or errors:
            raise ValueError(f"Unexpected ABI probe result {output} {errors}")
        print(output[0])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--probe", type=Path, help="C++ ABI probe linked against the matching library")
    options = parser.parse_args()
    if options.reference_only:
        if options.plain or options.native or options.probe:
            parser.error("--reference-only excludes all host paths")
    elif not options.plain or not options.native:
        parser.error("provide --plain and --native or choose --reference-only")
    if options.output:
        directory = options.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-normal-handles-")).resolve()
    try:
        verify(directory, options.plain and options.plain.resolve(strict=True),
               options.native and options.native.resolve(strict=True), options.probe)
    except Exception:
        print("Retained evidence in", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
