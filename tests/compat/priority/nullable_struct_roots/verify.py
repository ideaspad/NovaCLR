"""Verify nullable struct boxes, copies and GC roots against .NET 10."""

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
    "Control": 7, "Empty": 11, "Copy": 13, "Call": 17, "Wrong": 19, "Zero": 23,
    "Closed": 29, "Incompatible": 31, "TypeTest": 37, "Local": 41, "Argument": 43, "Stack": 47,
    "Copied": 53, "BoxRoot": 59, "Generic": 61, "ClosedRoot": 67, "ClosedMethod": 71,
    "Nested": 73, "Unwind": 79,
}


def case(name, mask):
    return "\t".join(["OptionalRoots", name, *(str(x ^ mask) for x in INPUTS)])


def run(work, *args, tiered=None):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    env.update(DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1", DOTNET_CLI_UI_LANGUAGE="en")
    if tiered is not None:
        env["DOTNET_TieredCompilation"] = str(tiered)
    result = subprocess.run(args, cwd=work, env=env, timeout=300, capture_output=True)
    output = result.stdout.decode("utf-8").splitlines()
    errors = result.stderr.decode("utf-8", errors="replace").splitlines()
    if result.returncode != 0:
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
                 "System.Reflection.Metadata", "System.Collections.Immutable",
                 "System.Runtime.InteropServices", "System.IO", "System.IO.FileSystem", "System.Runtime.Extensions")
    dll = work / "OptionalRoots.dll"
    args = ["dotnet", csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-deterministic+",
            "-optimize+", "-debug-", "-warnaserror+"]
    references = [f"-r:{refs / (lib + '.dll')}" for lib in libraries]
    run(work, *args, "-target:exe", f"-out:{dll}", *references, SOURCE / "Cases.cs", SOURCE / "Program.cs")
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
        raise ValueError("Unexpected reference entry order")
    cases = work / "cases.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    print(dll.name, "SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    print(f".NET {RUNTIME} matched {len(rows) * len(INPUTS)} reference observations", flush=True)
    return dll, cases, names


def audit(trace):
    rows = [line.split("\t") for line in trace.read_text(encoding="utf-8").splitlines()]
    members = [line.split("\t") for line in
               (trace.parent / "gc-members.tsv").read_text(encoding="utf-8").splitlines()]
    tokens = {(name, arity): token for name, arity, token in members}
    expected = {("Collect", "0"), ("Collect", "1"), ("WaitForPendingFinalizers", "0"), ("Helper", "0")}
    if len(members) != len(expected) or set(tokens) != expected:
        raise ValueError(f"Unexpected GC MemberRefs {members}")

    # Each entry first collects with a live root, then after dropping it.
    # Nested also collects generation zero before the first full collection.
    sites = {
        "Local": "Local", "Argument": "Keep", "Stack": "Interrupt", "Copied": "Duplicate",
        "BoxRoot": "Boxed", "ClosedRoot": "InspectClosed", "Nested": "HoldNested", "Unwind": "Throwing",
    }
    helper = tokens["Helper", "0"]
    collect = tokens["Collect", "0"]
    young = tokens["Collect", "1"]
    wait = tokens["WaitForPendingFinalizers", "0"]
    names = {helper, collect, young, wait}
    prefix = "OptionalRoots::"
    # Empty emits no calls or field accesses, so only the host reports it.
    if {row[4] for row in rows} != {prefix + name for name in MASKS if name != "Empty"}:
        raise ValueError("Unexpected trace entries")
    for name in MASKS:
        sequence = []
        if name == "Nested":
            sequence.append((prefix + sites[name], young))
        if name in sites:
            for site in (sites[name], "Released"):
                sequence.extend([(prefix + site, helper), (prefix + "Collect", collect), (prefix + "Collect", wait)])
        actual = [(method, token) for method, _, op, token, entry, _ in rows
                  if entry == prefix + name and op == "28" and token in names]
        if actual != sequence * len(INPUTS):
            raise ValueError(f"Unexpected GC sequence in {name} {actual}")

    # The audit host additionally identifies the service invoked at each call.
    if any(int(row[2], 16) >= 0x10000 for row in rows):
        services = {}
        for i, (caller, il, op, token, root, method) in enumerate(rows):
            if op != "28" or token not in (collect, wait, young):
                continue
            target = rows[i + 1]
            if (target[0], target[1], target[4], target[5]) != (caller, il, root, method):
                raise ValueError("GC service attributed to another call site")
            if int(target[2], 16) < 0x10000 or services.setdefault(token, target[2]) != target[2]:
                raise ValueError("Missing or inconsistent GC service")
        if services[collect] != services[young] or services[collect] == services[wait]:
            raise ValueError("Unexpected GC service identities")
    print(f"Verified {len(sites) * 2 * len(INPUTS)} full and {len(INPUTS)} young collections")


def verify(work, plain, native):
    dll, table, names = prepare(work)
    if plain is None:
        return
    if plain.samefile(native):
        raise ValueError("Supply separate ordinary and trace hosts")
    # Exercise the same image with a different first closed layout.
    reverse = work / "reverse.tsv"
    rows = table.read_text(encoding="ascii").splitlines()
    reverse.write_text("\n".join(reversed(rows)) + "\n", encoding="ascii")
    for label, path, order in (("forward", table, names), ("reverse", reverse, names[::-1])):
        trace = work / f"{label}.trace.tsv"
        expected = [f"PASS OptionalRoots::{name} {len(INPUTS)}" for name in order]
        expected.append(f"NovaCLR priority methods={len(names)} rows={len(INPUTS) * len(names)} exceptions=0")
        for host, traced in ((plain, False), (native, True)):
            output, errors = run(work, host, dll, path, *([trace] if traced else []))
            (work / f"{label}-{host.stem}.log").write_text("\n".join(output + errors) + "\n", encoding="utf-8")
            if output != expected or errors:
                raise ValueError(f"Unexpected host results {output} {errors}")
            print(host.name, label, "matched", len(names) * len(INPUTS), "nullable value observations")
        audit(trace)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    options = parser.parse_args()
    if options.reference_only:
        if options.plain or options.native:
            parser.error("--reference-only excludes all host paths")
    elif not options.plain or not options.native:
        parser.error("provide --plain and --native or choose --reference-only")
    if options.output:
        directory = options.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-nullable-structs-")).resolve()
    try:
        verify(directory, options.plain and options.plain.resolve(strict=True),
               options.native and options.native.resolve(strict=True))
    except Exception:
        print("Retained evidence in", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
