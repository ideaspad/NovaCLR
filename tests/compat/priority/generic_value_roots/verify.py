"""Verify copies and GC roots inside closed generic structs against .NET 10."""

import argparse
from collections import Counter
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
    "Returned": 11, "Nested": 13, "Plain": 17, "ClearLeaf": 19, "Copy": 23, "Overwrite": 29,
    "DifferentLayouts": 31, "Variable": 37, "Stack": 41, "Argument": 43, "DirectWeak": 47, "GenericMethod": 53,
    "Wrapper": 59,
}


def case(name, mask):
    return "\t".join(["GenericRoots", name, *(str(x ^ mask) for x in INPUTS)])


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
    dll = work / "GenericRoots.dll"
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
    if {row[4] for row in rows} != {"GenericRoots::" + name for name in MASKS}:
        raise ValueError("Missing or unexpected entry plans")

    # Both trace hosts report the actual IL calls. Only the BCL audit host
    # adds service events, which must then agree with the IL call counts.
    members = [line.split("\t") for line in
               (trace.parent / "gc-members.tsv").read_text(encoding="utf-8").splitlines()]
    tokens = {(name, arity): token for name, arity, token in members}
    expected = {("Collect", "0"), ("Collect", "1"), ("WaitForPendingFinalizers", "0"), ("Helper", "0")}
    if len(members) != len(expected) or set(tokens) != expected:
        raise ValueError(f"Unexpected GC MemberRefs {members}")
    full_call = tokens["Collect", "0"]
    young_call = tokens["Collect", "1"]
    wait_call = tokens["WaitForPendingFinalizers", "0"]
    audited = any(int(row[2], 16) >= 0x10000 for row in rows)
    if audited:
        collect, wait = dict.fromkeys(op for method, _, op, _, _, _ in rows
                                      if method == "GenericRoots::Collect" and op != "28")
    full = {
        "Returned": 1, "Nested": 0, "Plain": 1, "ClearLeaf": 2, "Copy": 4, "Overwrite": 1,
        "DifferentLayouts": 1, "Variable": 2, "Stack": 1, "Argument": 2, "DirectWeak": 1, "GenericMethod": 2,
        "Wrapper": 2,
    }
    young = {"DirectWeak"}
    for name in MASKS:
        entry = "GenericRoots::" + name
        calls = Counter(token for _, _, op, token, root, _ in rows if root == entry and op == "28")
        if (calls[full_call] != full[name] * len(INPUTS) or calls[wait_call] != full[name] * len(INPUTS) or
                calls[young_call] != int(name in young) * len(INPUTS)):
            raise ValueError(f"Unexpected GC calls in {name} {calls}")
        if audited:
            events = Counter(op for _, _, op, _, root, _ in rows if root == entry)
            if events[wait] != calls[wait_call] or events[collect] != calls[full_call] + calls[young_call]:
                raise ValueError(f"Unexpected collection service count in {name} {events}")
    helpers = Counter((root, method) for method, _, op, token, root, _ in rows
                      if op == "28" and token == tokens["Helper", "0"])
    paths = {
        "Returned": {"Matches": 1}, "Plain": {"Plain": 1}, "ClearLeaf": {"ClearLeaf": 2},
        "Copy": {"Rewrite": 1, "Copy": 1, "Matches": 2}, "Overwrite": {"Overwrite": 1},
        "DifferentLayouts": {"DifferentLayouts": 1}, "Variable": {"Variable": 2},
        "Stack": {"CollectAndReturn": 1}, "Argument": {"Reassign": 2},
        "DirectWeak": {"DirectWeak": 1}, "GenericMethod": {"Forward": 2},
        "Wrapper": {"Wrapper": 2},
    }
    wanted = {("GenericRoots::" + root, "GenericRoots::" + method): count * len(INPUTS)
              for root, calls in paths.items() for method, count in calls.items()}
    if helpers != wanted:
        raise ValueError(f"Unexpected collection sites {helpers}")
    fields = {op for _, _, op, token, _, _ in rows if token.startswith("0A") and op in {"7B", "7C", "7D"}}
    if fields != {"7B", "7C", "7D"}:
        raise ValueError(f"Missing closed field operations {fields}")
    print(f"Verified {sum(full.values()) * len(INPUTS)} full collections, "
          f"{len(young) * len(INPUTS)} young collections and {len(wanted)} collection sites")


def verify(work, plain, native):
    dll, table, names = prepare(work)
    if plain is None:
        return
    if plain.samefile(native):
        raise ValueError("Supply separate ordinary and trace hosts")
    # Entry plans share image storage. Vary the first closed owner and the
    # sequence in which the image acquires its plan-local value layouts.
    reverse = work / "reverse.tsv"
    rows = table.read_text(encoding="ascii").splitlines()
    reverse.write_text("\n".join(reversed(rows)) + "\n", encoding="ascii")
    for label, path, order in (("forward", table, names), ("reverse", reverse, names[::-1])):
        trace = work / f"{label}.trace.tsv"
        expected = [f"PASS GenericRoots::{name} {len(INPUTS)}" for name in order]
        expected.append(f"NovaCLR priority methods={len(names)} rows={len(INPUTS) * len(names)} exceptions=0")
        for host, traced in ((plain, False), (native, True)):
            output, errors = run(work, host, dll, path, *([trace] if traced else []))
            (work / f"{label}-{host.stem}.log").write_text("\n".join(output + errors) + "\n", encoding="utf-8")
            if output != expected or errors:
                raise ValueError(f"Unexpected host results {output} {errors}")
            print(host.name, label, "matched", len(names) * len(INPUTS), "generic value observations")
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
        directory = Path(tempfile.mkdtemp(prefix="novaclr-generic-value-roots-")).resolve()
    try:
        verify(directory, options.plain and options.plain.resolve(strict=True),
               options.native and options.native.resolve(strict=True))
    except Exception:
        print("Retained evidence in", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
