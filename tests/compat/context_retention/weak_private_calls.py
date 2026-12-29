"""Compare weak delegate and collectible private assembly lifetimes with .NET 10."""

import argparse
from collections import Counter
from pathlib import Path
import shutil
import tempfile

from verify import FX, INPUTS, build, fingerprint, run

METHODS = {
    "Orphan": 3, "Implicit": 3, "Rooted": 2, "Clone": 2, "NestedClone": 2,
    "LocalStatic": 2, "LocalClosed": 2, "ClosedNull": 2, "OpenInstance": 2, "Retarget": 4, "List": 2,
    "Multicast": 2, "Query": 2, "Overflow": 2, "Save": 2, "Recall": 1, "Drop": 1, "OutputSlot": 1,
}
OWNER = "WeakPrivateCalls"
# The private Worker has one static field. Its initializer writes the starting
# value once per context, and Next reads and writes it on each call.
PRIVATE_CALLS = {
    # (Next calls, new cursors) per input. Recall reuses the last Save cursor.
    "Orphan": (1, 1), "Implicit": (1, 1), "Rooted": (2, 1), "Clone": (1, 1),
    "NestedClone": (2, 2), "Retarget": (2, 2), "List": (2, 2), "Multicast": (4, 2),
    "Query": (2, 1), "Save": (1, 1), "Recall": (2, 0), "Drop": (1, 1), "OutputSlot": (2, 2),
}


def table_line(name):
    return "\t".join([OWNER, name, *(str(x ^ 15) for x in INPUTS)])


def prepare(work):
    original = build(work, "initial", "Worker", "--disable-build-servers")
    alternate = build(work, "other", "Worker", "--disable-build-servers", "-p:Alternate=true")
    entry = build(work, "entry", OWNER, "--disable-build-servers", f"-p:Original={original}",
                  f"-p:Replacement={alternate}")
    for path in (original, alternate, entry):
        fingerprint(path)
    if original.read_bytes() == alternate.read_bytes() or set(entry.parent.glob("*.dll")) != {entry}:
        raise ValueError("Both Worker payloads must be distinct and only embedded in the application")

    for tier in (0, 1):
        rows = run(work, f"reference-{tier}", "dotnet", "--fx-version", FX, entry, tiered=tier)
        if rows != [FX, *map(table_line, METHODS)]:
            raise ValueError(f"Unexpected .NET {FX} reference with tiering={tier}: {rows}")
        for name in ("slots", "drain"):
            (work / f"{name}.txt").rename(work / f"{name}-{tier}.txt")
    for name in ("slots", "drain"):
        if (work / f"{name}-0.txt").read_bytes() != (work / f"{name}-1.txt").read_bytes():
            raise ValueError(f"Inconsistent {name} sites between reference runs")
    cases = work / "expected.tsv"
    cases.write_text("\n".join(rows[1:]) + "\n", encoding="utf-8", newline="\n")
    fingerprint(cases)
    print(f".NET {FX} TieredCompilation=0,1 methods={len(METHODS)} rows={len(METHODS) * len(INPUTS)}")
    return entry, original, alternate, cases


def variants(work, entry):
    # The Microsoft reference identifies ldloca.s at the real TryGetTarget call.
    # Redirect its output to real locals without changing any token or signature.
    body, address, token, named, obj = (work / "slots-0.txt").read_text(encoding="utf-8").splitlines()
    code = bytes.fromhex(body)
    il = int(address)
    raw = entry.read_bytes()
    if raw.count(code) != 1 or code[il] != 0x12 or code[il + 2] != 0x6f:
        raise ValueError("OutputSlot must contain the reported ldloca.s and callvirt")
    if len({code[il + 1], int(named), int(obj)}) != 3:
        raise ValueError("Expected distinct Func<int,int>, Step and Object local variables")
    offset = raw.index(code) + il + 1
    for label, slot in (("named", named), ("object", obj)):
        folder = work / label
        folder.mkdir()
        changed = bytearray(raw)
        changed[offset] = int(slot)
        image = folder / entry.name
        image.write_bytes(changed)
        yield label, image, f"0x{token} IL_{il + 2:04X}"


def summary(methods):
    return f"NovaCLR priority methods={methods} rows={methods * len(INPUTS)} exceptions=0"


def trace_roots(path, expected):
    sites = []
    names = []
    for row in (path.parent / "drain-0.txt").read_text(encoding="utf-8").splitlines():
        name, method, il, token = row.split("\t")
        names.append(name)
        sites.append((method, il, token))
    if names != ["System.GC::Collect", "System.GC::WaitForPendingFinalizers", f"{OWNER}::Outstanding"]:
        raise ValueError(f"Unexpected collection loop: {names}")
    one_cycle = sites[:2] * 4 + sites[2:]
    actual = []
    private = Counter()
    for line in path.read_text(encoding="utf-8").splitlines():
        method, il, op, token, root, caller = line.split("\t")
        if method == f"{OWNER}::Drain" and op == "28":
            actual.append((root, caller, il, token))
        if method in ("Tools.Entry::Next", "Tools.Entry::.cctor") and op in ("7E", "80"):
            private[root, method, op] += 1
    wanted = [(f"{OWNER}::{name}", *site) for name in expected for _ in INPUTS
              for site in one_cycle * METHODS[name]]
    if actual != wanted:
        raise ValueError(f"Wrong collection sites or order in {path}: got {len(actual)}, expected {len(wanted)}")
    cursors = Counter()
    for name in expected:
        calls, initializers = PRIVATE_CALLS.get(name, (0, 0))
        root = f"{OWNER}::{name}"
        for op in ("7E", "80"):
            cursors[root, "Tools.Entry::Next", op] = calls * len(INPUTS)
        cursors[root, "Tools.Entry::.cctor", "80"] = initializers * len(INPUTS)
    if private != cursors:
        raise ValueError(f"Private cursor trace mismatch in {path}: {private - cursors}, {cursors - private}")


def replay(work, entry, original, alternate, cases, plain, audit):
    if plain.samefile(audit):
        raise ValueError("Expected separate ordinary and audit hosts")
    recovery = ("Rooted", "Orphan")
    negative = work / "rejected.tsv"
    negative.write_text("\n".join(map(table_line, ("OutputSlot", *recovery))) + "\n",
                        encoding="utf-8", newline="\n")
    changed = list(variants(work, entry))
    for mode, host in (("plain", plain), ("audit", audit)):
        fingerprint(host)
        for label, dependency in (("isolated", None), ("initial", original), ("other", alternate)):
            tag = f"{mode}-{label}"
            trace = work / f"{tag}.tsv"
            deps = ("--load", dependency) if dependency else ()
            args = [trace] if mode == "audit" else []
            out = run(work, tag, host, *deps, entry, cases, *args)
            if out != [*(f"PASS {OWNER}::{m} 5" for m in METHODS), summary(len(METHODS))] or (
                    work / f"{tag}.err").read_bytes():
                raise ValueError(f"Unexpected output in {tag}: {out}")
            if args:
                trace_roots(trace, METHODS)
            print(tag, out[-1], flush=True)

        for label, altered, site in changed:
            tag = f"{mode}-{label}"
            trace = work / f"{tag}.tsv"
            args = [trace] if mode == "audit" else []
            out = run(work, tag, host, altered, negative, *args, expected_exit=1)
            errors = (work / f"{tag}.err").read_text(encoding="utf-8").splitlines()
            expected = []
            for x in INPUTS:
                expected.extend([
                    f"{OWNER}::OutputSlot input={x} expected={x ^ 15} actual=-2147483648 status=3",
                    f"  invoke: {site}: invalid weak target output [{entry.name}!{OWNER}.OutputSlot]",
                ])
            if errors != expected or out != [*(f"PASS {OWNER}::{m} 5" for m in recovery), summary(3)]:
                raise ValueError(f"Wrong rejection or recovery in {tag}: {errors}, {out}")
            if args:
                trace_roots(trace, recovery)
                if f"\t{OWNER}::OutputSlot\t" in trace.read_text(encoding="utf-8"):
                    raise ValueError("Rejected method dispatched")
            print(tag, site, "rejected=5 recovered=10", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--plain", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if bool(args.plain) != bool(args.audit):
        parser.error("--plain and --audit must be used together")
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-weak-private-"))
    try:
        fixture = prepare(work)
        if args.plain:
            replay(work, *fixture, args.plain.resolve(strict=True), args.audit.resolve(strict=True))
    except BaseException:
        print("Retained inputs", work)
        raise
    if not args.output:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
