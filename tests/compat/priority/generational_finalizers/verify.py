"""Compare generation-specific weak wrapper and resurrection behavior with .NET 10."""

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

# Finalizer 1, finalizer 2, state seen while the owner is resurrected.
OBSERVATIONS = {
    "Young": (77, 78, 1),
    "Promoted": (125, 78, 31),
    "Tenured": (125, 126, 31),
    "Split": (93, 94, 11),
    "Mixed": (125, 94, 31),
    "StaticOne": (125, 78, 31),
    "StaticTwo": (125, 126, 31),
    "OldOwner": (126, 78, 31),
    "Boxed": (125, 126, 31),
    "Array": (125, 78, 31),
    "Rearm": (125, 126, 31),
    "Cancel": (125, 0, 31),
}
MASKS = {key: a | (b << 8) | (c << 16) for key, (a, b, c) in OBSERVATIONS.items()}
MASKS.update(PlainAge=12, TypedAge=12, ReadOnly=7, Overloads=15, StaticResume=3)


def run(work, *args, code=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    env.update(DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1", DOTNET_CLI_UI_LANGUAGE="en")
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
    libraries = ("System.Runtime", "System.Console", "System.Collections", "System.Reflection", "System.Linq")
    dll = work / "GenerationalFinalizers.dll"
    run(work, "dotnet", csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-deterministic+",
        "-optimize+", "-debug-", "-warnaserror+", "-target:exe", f"-out:{dll}",
        *(f"-r:{refs / (lib + '.dll')}" for lib in libraries), SOURCE / "Cases.cs", SOURCE / "Program.cs")
    framework = {"name": "Microsoft.NETCore.App", "version": RUNTIME}
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": framework}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    expected = []
    for name, mask in MASKS.items():
        values = [x ^ (0 if name == "StaticResume" and not x else mask) for x in INPUTS]
        expected.append(f"GenerationCases\t{name}\t" + "\t".join(map(str, values)))
    rows, errors = run(work, "dotnet", "--fx-version", RUNTIME, dll)
    if rows != expected or errors:
        raise ValueError(f"Unexpected .NET observations or invocation order {rows} {errors}")
    cases = work / "cases.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    print(dll.name, "SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    print(f".NET {RUNTIME} matched {len(rows) * len(INPUTS)} reference observations", flush=True)
    return dll, cases


def reject(work, host, dll, audit):
    methods = ("Table", "Erased")
    cases = work / "reject.tsv"
    cases.write_text("".join(f"RejectedGenerations\t{name}" + "\t0" * len(INPUTS) + "\n" for name in methods),
                     encoding="ascii")
    trace = work / "reject_dispatch.tsv"
    output, errors = run(work, host, dll, cases, *([trace] if audit else []), code=1)
    if output != ["NovaCLR priority methods=2 rows=10 exceptions=0"] or len(errors) != 20:
        raise ValueError(f"Unexpected rejection output {output} {errors}")
    pairs = iter(zip(errors[::2], errors[1::2]))
    for name in methods:
        for value in INPUTS:
            diagnostic, reason = next(pairs)
            expected = (f"RejectedGenerations::{name} input={value} expected=0 "
                        "actual=-2147483648 status=3")
            suffix = f"operand type mismatch [GenerationalFinalizers.dll!RejectedGenerations.{name}]"
            if diagnostic != expected or " IL_" not in reason or not reason.endswith(suffix):
                raise ValueError(f"Expected clean rejection {expected}, got {diagnostic} {reason}")
    if audit and trace.stat().st_size:
        raise ValueError("Rejected method executed before validation")


def audit_trace(trace):
    finalizer = "Epoch::Finalize"
    release = "GenerationCases::Release"
    entries = set()
    writes = {}
    for row in trace.read_text(encoding="utf-8").splitlines():
        caller, site, opcode, token, entry, _ = row.split("\t")
        entries.add(entry)
        if caller in (finalizer, release) and opcode == "80":
            writes.setdefault(entry, []).append((caller, site, token))
    if entries != {f"GenerationCases::{name}" for name in MASKS}:
        raise ValueError(f"Unexpected execution trace {entries}")
    # Calls, First, Saved, Saved = null, Calls, Second. Bind sites from the
    # current DLL so metadata row numbers can change with the compiler.
    pattern = writes.get("GenerationCases::Young", [])[:6]
    if [item[0] for item in pattern] != [finalizer] * 3 + [release] + [finalizer] * 2:
        raise ValueError(f"Unexpected finalizer and release sequence {pattern}")
    tokens = [item[2] for item in pattern]
    if pattern[0] != pattern[4] or tokens[2] != tokens[3] or len(set(tokens)) != 4:
        raise ValueError(f"Unexpected static field identities {pattern}")
    expected = {
        f"GenerationCases::{name}": (pattern[:4] if name == "Cancel" else pattern) * len(INPUTS)
        for name in OBSERVATIONS
    }
    if writes != expected:
        mismatches = set(writes) ^ set(expected)
        mismatches.update(key for key in expected if writes.get(key) != expected[key])
        raise ValueError(f"Unexpected ordered finalizer writes in {sorted(mismatches)}")
    print("Verified 115 managed finalizer executions and 60 resurrection releases in order")


def verify(work, plain, audit):
    dll, cases = prepare(work)
    if plain is None:
        return
    expected = [f"PASS GenerationCases::{name} {len(INPUTS)}" for name in MASKS]
    expected.append(f"NovaCLR priority methods={len(MASKS)} rows={len(INPUTS) * len(MASKS)} exceptions=0")
    trace = work / "dispatch.tsv"
    for host, traced in ((plain, False), (audit, True)):
        output, errors = run(work, host, dll, cases, *([trace] if traced else []))
        if output != expected or errors:
            raise ValueError(f"Unexpected output from {host} {output} {errors}")
        reject(work, host, dll, traced)
        print(host.name, "matched 85 observations and preserved all 10 rejection sentinels")
    audit_trace(trace)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    options = parser.parse_args()
    if options.reference_only:
        if options.plain or options.native:
            parser.error("--reference-only excludes both host paths")
    elif not options.plain or not options.native:
        parser.error("provide --plain and --native or choose --reference-only")
    if options.output:
        directory = options.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-generational-finalizers-")).resolve()
    try:
        verify(directory, options.plain and options.plain.resolve(strict=True),
               options.native and options.native.resolve(strict=True))
    except Exception:
        print("Retained evidence in", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
