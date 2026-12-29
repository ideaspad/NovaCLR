"""Verify GCHandle ownership of WeakReference wrappers against .NET 10."""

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
    "Local": 11, "Alias": 13, "CastOnly": 17, "Typed": 19,
    "Start": 23, "Collect": 29, "Resume": 31, "Released": 37,
    "Identity": 41, "Borrowed": 43, "Publish": 47, "Change": 53,
    "Clear": 59, "Expired": 61, "Cycle": 67,
}


def case(name, mask):
    return "\t".join(["WeakOwners", name, *(str(x ^ mask) for x in INPUTS)])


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
    dll = work / "WeakOwners.dll"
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
        raise ValueError("The aliases require the same order across calls")
    cases = work / "cases.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    print(dll.name, "SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    print(f".NET {RUNTIME} matched {len(rows) * len(INPUTS)} reference observations", flush=True)
    return dll, cases, names


def reject(work, host, dll, traced):
    table = work / "casts.tsv"
    trace = work / "casts.trace.tsv"
    names = ("Untyped", "Typed", "SameWidth")
    # The reference program also requires every one of these casts to throw.
    rows = []
    for name in names:
        rows.append("\t".join(["WrongOwners", name, *["0"] * len(INPUTS)]))
        rows.append(case("Identity", MASKS["Identity"]))
    table.write_text("\n".join(rows) + "\n", encoding="ascii")
    output, errors = run(work, host, dll, table, *([trace] if traced else []), code=1)
    (work / f"{host.stem}-casts.log").write_text("\n".join(output + errors) + "\n", encoding="utf-8")
    expected = ["PASS WeakOwners::Identity 5"] * len(names)
    expected.append("NovaCLR priority methods=6 rows=30 exceptions=15")
    if output != expected or len(errors) != 2 * len(INPUTS) * len(names):
        raise ValueError(f"Unexpected invalid-cast results {output} {errors}")
    pairs = iter(zip(errors[::2], errors[1::2]))
    for name in names:
        for x in INPUTS:
            detail, reason = next(pairs)
            if (detail != f"WrongOwners::{name} input={x} expected=0 actual=-2147483648 status=6" or
                    not reason.endswith(f": System.InvalidCastException [WeakOwners.dll!WrongOwners.{name}]")):
                raise ValueError(f"Unexpected exception or published result {detail} {reason}")
    if traced:
        entries = {row.split("\t")[4] for row in trace.read_text(encoding="utf-8").splitlines()}
        if entries != {"WeakOwners::Identity", *(f"WrongOwners::{n}" for n in names)}:
            raise ValueError(f"Incomplete cast audit {entries}")


def audit(trace):
    rows = [line.split("\t") for line in trace.read_text(encoding="utf-8").splitlines()]
    if {row[4] for row in rows} != {"WeakOwners::" + name for name in MASKS}:
        raise ValueError("Missing or unexpected entry plans")
    writes = [(entry, token) for caller, _, op, token, entry, _ in rows
              if caller == "Seed::Finalize" and op == "80"]
    # Resolve identities from this DLL, then match the first three stores,
    # the clear of the rescue root, and the second callback in the next plan.
    stamp, calls, held = dict.fromkeys(token for _, token in writes)
    events = []
    for caller, _, op, token, entry, _ in rows:
        if op != "80":
            continue
        if caller == "Seed::Finalize":
            events.append((entry, token))
        elif caller == "WeakOwners::Collect" and token == held:
            events.append((entry, "drop"))
    expected = [("WeakOwners::Collect", t) for t in (stamp, calls, held, "drop")]
    expected.extend(("WeakOwners::Resume", t) for t in (stamp, calls))
    if events != expected:
        raise ValueError(f"Wrong finalizer or resurrection order {events}")
    print("Verified two finalizations with rescue and release between callbacks")


def verify(work, plain, native):
    dll, table, names = prepare(work)
    if plain is None:
        return
    if plain.samefile(native):
        raise ValueError("Supply separate ordinary and audit hosts")
    trace = work / "dispatch.tsv"
    expected = [f"PASS WeakOwners::{name} {len(INPUTS)}" for name in names]
    expected.append(f"NovaCLR priority methods={len(names)} rows={len(INPUTS) * len(names)} exceptions=0")
    for host, traced in ((plain, False), (native, True)):
        output, errors = run(work, host, dll, table, *([trace] if traced else []))
        (work / f"{host.stem}.log").write_text("\n".join(output + errors) + "\n", encoding="utf-8")
        if output != expected or errors:
            raise ValueError(f"Unexpected host results {output} {errors}")
        reject(work, host, dll, traced)
        print(host.name, "matched 75 results, 15 invalid casts and 15 recovery rows")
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
        directory = Path(tempfile.mkdtemp(prefix="novaclr-weak-owners-")).resolve()
    try:
        verify(directory, options.plain and options.plain.resolve(strict=True),
               options.native and options.native.resolve(strict=True))
    except Exception:
        print("Retained evidence in", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
