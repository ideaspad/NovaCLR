"""Check closed weak targets, resurrection and weak handle lifetime against .NET 10."""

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

# Ticket and Looped record each callback generation as a decimal digit.
# The other masks certify that all intermediate checks in each entry passed.
MASKS = {
    "Observe": 12, "Suppress": 1, "Reverse": 1, "Twice": 12, "Restore": 12, "Baseline": 12,
    "Narrow": 43, "Long": 47, "Interleaved": 2212, "InterleavedCancel": 212, "PairHold": 97,
    "Reuse": 53, "Field": 59, "Empty": 61, "Nested": 67, "Vector": 71, "OutputSlot": 73,
    "Constrained": 79, "ObjectSlot": 101, "Publish": 83, "Resume": 89,
}


def case(name, mask, owner="WeakCycles"):
    return "\t".join([owner, name, *(str(x ^ mask) for x in INPUTS)])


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
    dll = work / "WeakCycles.dll"
    run(work, "dotnet", csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-deterministic+",
        "-optimize+", "-debug-", "-warnaserror+", "-target:exe", f"-out:{dll}",
        *(f"-r:{refs / (lib + '.dll')}" for lib in libraries), SOURCE / "Cases.cs", SOURCE / "Program.cs")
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
    if names[-2:] != ["Publish", "Resume"]:
        raise ValueError("The retained owner needs two consecutive entry plans")
    cases = work / "cases.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    print(dll.name, "SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    print(f".NET {RUNTIME} matched {len(rows) * len(INPUTS)} reference observations", flush=True)
    return dll, cases, names


def mutate(work, dll):
    head, *rows = (work / "slots.txt").read_text(encoding="utf-8-sig").splitlines()
    body = bytes.fromhex(head)
    image = dll.read_bytes()
    slots = dict(row.split(" ", 1) for row in rows)
    # Each out argument is ldloca.s followed by callvirt on a MemberRef.
    sites = [i for i in range(len(body) - 6)
             if body[i] == 0x12 and body[i + 2] == 0x6f and body[i + 6] == 0x0a]
    kinds = [slots[str(body[i + 1])] for i in sites]
    expected = ["Packet`1[System.Int32]", "Packet`1[System.UInt32]", "Packet`1[System.Int64]", "System.Object"]
    if image.count(body) != 1 or kinds != expected:
        raise ValueError(f"Expected four distinct output slots, got {kinds}")
    for label, site in zip(("unsigned", "wide", "base"), sites[1:]):
        data = bytearray(image)
        data[image.index(body) + sites[0] + 1] = body[site + 1]
        path = work / f"{label}.dll"
        path.write_bytes(data)
        yield path, "OutputSlot", 3, "invalid weak target output"

    # Keep the outer WeakReference TypeRef and replace only the string in
    # WeakReference<Bound<string>> with int, which violates 'where T : class'.
    token = int((work / "constraint.txt").read_text(encoding="utf-8-sig"))
    coded = (token & 0xffffff) << 2
    if token >> 24 != 2 or coded >= 128:
        raise ValueError("Expected a one-byte local Bound<T> token")
    tail = bytes((1, 0x15, 0x12, coded, 1, 0x0e))
    hits = [i for i in range(4, len(image)) if image.startswith(tail, i)
            and image[i - 4:i - 1] == b"\x09\x15\x12" and image[i - 1] & 3 == 1]
    if len(hits) != 1:
        raise ValueError("Expected a unique constrained weak TypeSpec")
    data = bytearray(image)
    data[hits[0] + len(tail) - 1] = 8
    path = work / "constraint.dll"
    path.write_bytes(data)
    yield path, "Constrained", 5, "generic special constraint failed"


def rejected(work, host, dll, audit, owner, name, status, message, before, after):
    label = dll.stem + "-reject"
    cases = work / f"{label}.tsv"
    mask = MASKS.get(name)
    target = case(name, mask) if mask else "\t".join([owner, name, *("0" for _ in INPUTS)])
    rows = before + [target] + after
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    trace = work / f"{label}.trace.tsv"
    output, errors = run(work, host, dll, cases, *([trace] if audit else []), code=1)
    expected = [f"PASS {owner}::{row.split()[1]} {len(INPUTS)}" for row in before + after]
    expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows) * len(INPUTS)} exceptions=0")
    if output != expected or len(errors) != 2 * len(INPUTS):
        raise ValueError(f"Unexpected rejection output {output} {errors}")
    for x, detail, reason in zip(INPUTS, errors[::2], errors[1::2]):
        answer = x ^ mask if mask else 0
        diagnostic = f"{owner}::{name} input={x} expected={answer} actual=-2147483648 status={status}"
        if detail != diagnostic or not reason.endswith(f": {message} [WeakCycles.dll!{owner}.{name}]"):
            raise ValueError(f"Unexpected refusal {detail} {reason}")
    if audit:
        entries = {line.split("\t")[4] for line in trace.read_text(encoding="utf-8").splitlines()}
        allowed = {f"{owner}::{row.split()[1]}" for row in before + after}
        if status == 5 and name == "Stale":
            # This error is detected when resolving the cookie at execution.
            allowed.add(f"{owner}::{name}")
        if entries != allowed:
            raise ValueError(f"Unexpected execution in rejection trace {entries}")


def refuse(work, host, dll, audit):
    for mutated, name, status, message in mutate(work, dll):
        rejected(work, host, mutated, audit, "WeakCycles", name, status, message,
                 [], [case("Narrow", MASKS["Narrow"])])
    owner = "RejectedCookies"
    rejected(work, host, dll, audit, owner, "Stale", 5, "stale or foreign GC handle",
             [case("Free", 103, owner)], [case("Recover", 107, owner)])


def audit_trace(trace):
    rows = [line.split("\t") for line in trace.read_text(encoding="utf-8").splitlines()]
    if any(len(row) != 6 for row in rows) or {r[4] for r in rows} != {f"WeakCycles::{k}" for k in MASKS}:
        raise ValueError("Missing or malformed trace entry")

    def tokens(caller, opcode):
        return list(dict.fromkeys(row[3] for row in rows if row[0] == caller and row[2] == opcode))

    # Identify the user callback and its rescue field from this DLL.
    record, = [token for token in tokens("Ticket`1::Finalize", "28") if token.startswith("06")]
    saved, = tokens("WeakCycles::Release", "80")
    seen, ages, calls, rescued = tokens("Looped`1::Finalize", "80")
    events = {key: "" for key in MASKS}
    writes = {key: [] for key in MASKS}
    for caller, _, opcode, token, entry, _ in rows:
        name = entry.split("::")[1]
        if caller == "Ticket`1::Finalize" and opcode == "28" and token == record:
            events[name] += "C"
        elif caller in {"Ledger::Enter", "WeakCycles::Release"} and opcode == "80" and token == saved:
            events[name] += "S" if caller == "Ledger::Enter" else "R"
        elif caller == "Looped`1::Finalize" and opcode == "80":
            writes[name].append(token)

    expected = {key: "" for key in MASKS}
    for name in ("Observe", "Twice", "Restore", "Baseline", "Suppress", "Reverse"):
        expected[name] = ("CSRC" if MASKS[name] == 12 else "CSR") * len(INPUTS)
    expected.update(Publish="CSR", Resume="C")
    if events != expected:
        raise ValueError(f"Unexpected callback, save or release order {events}")
    # The two generic instances can finish in either order within a collection.
    counts = {"Interleaved": 4, "InterleavedCancel": 3, "PairHold": 3}
    for name, fields in writes.items():
        count = counts.get(name, 0) * len(INPUTS)
        saves = 2 * len(INPUTS) if count else 0
        if any(fields.count(t) != count for t in (seen, ages, calls)) or fields.count(rescued) != saves:
            raise ValueError(f"Unexpected closed callback field counts for {name}")
    print("Verified 52 Ticket callbacks with 31 saves and releases, 50 Looped callbacks with 30 saves")


def verify(work, plain, audit):
    dll, cases, names = prepare(work)
    if plain is None:
        return
    if plain.samefile(audit):
        raise ValueError("Supply separate ordinary and trace hosts")
    expected = [f"PASS WeakCycles::{name} {len(INPUTS)}" for name in names]
    expected.append(f"NovaCLR priority methods={len(names)} rows={len(INPUTS) * len(names)} exceptions=0")
    trace = work / "dispatch.tsv"
    for host, traced in ((plain, False), (audit, True)):
        output, errors = run(work, host, dll, cases, *([trace] if traced else []))
        if output != expected or errors:
            raise ValueError(f"Unexpected output from {host} {output} {errors}")
        refuse(work, host, dll, traced)
        print(host.name, "matched 105 results, 25 refusals and 30 control rows")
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
            parser.error("--reference-only excludes all host paths")
    elif not options.plain or not options.native:
        parser.error("provide --plain and --native or choose --reference-only")
    if options.output:
        directory = options.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-closed-weak-targets-")).resolve()
    try:
        verify(directory, options.plain and options.plain.resolve(strict=True),
               options.native and options.native.resolve(strict=True))
    except Exception:
        print("Retained evidence in", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
