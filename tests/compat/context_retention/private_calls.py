"""Compare stream-loaded managed calls, private state, binding and GC with .NET 10."""

import argparse
from pathlib import Path
import shutil
import tempfile

from generations import compare
from verify import FX, INPUTS, build, fingerprint, run

METHODS = (
    "Lookup", "Next", "Parallel", "Identity", "Exact", "Targets", "LastDelegate", "Implicit",
    "Field", "Save", "Recall", "Drop", "Dependency", "LastType", "Scope", "Depth", "Overflow",
    "Clone", "Local", "Reflected", "LastMethod", "Missing", "Retry", "Ownership", "Query", "List",
)


def expected(method, x):
    if method == "Next":
        return x ^ 20
    if method == "Local":
        return x ^ 74
    if method == "Depth":
        return x ^ ((x & 7) + 1)
    if method == "Overflow":
        return min(x + 1, 2**31 - 1)
    return x ^ 15


def reference(work, caller):
    wanted = ["\t".join([caller.stem, name, *(str(expected(name, x)) for x in INPUTS)])
              for name in METHODS]
    for tier in (0, 1):
        rows = run(work, f"reference-{tier}", "dotnet", "--fx-version", FX, caller, tiered=tier)
        print(f"Microsoft .NET TieredCompilation={tier}", *rows, sep="\n", flush=True)
        if rows != [FX, *wanted]:
            raise ValueError(f"unexpected reference results with tier={tier}")
    cases = work / "expected.tsv"
    cases.write_text("\n".join(rows[1:]) + "\n", encoding="utf-8", newline="\n")
    fingerprint(cases)
    return cases


def verify(work, native, budget):
    original = build(work, "first", "Worker")
    alternate = build(work, "second", "Worker", "-p:Alternate=true")
    relay = build(work, "relay", "Relay", f"-p:Original={original}")
    entry = build(work, "entry", "PrivateCalls", f"-p:Original={original}",
                  f"-p:Replacement={alternate}", f"-p:Relay={relay}")
    for image in (original, alternate, relay, entry):
        fingerprint(image)
    if original.read_bytes() == alternate.read_bytes() or set(entry.parent.glob("*.dll")) != {entry}:
        raise ValueError("payloads must differ and must not be present beside the entry assembly")
    cases = reference(work, entry)
    if not native:
        return
    fingerprint(native)
    compare(work, "plain", native, entry, cases, METHODS)
    # Host registration alone grants no visibility into a stream-owned scope.
    compare(work, "registered", native, entry, cases, METHODS, original)
    compare(work, "reverse", native, entry, cases, METHODS, relay, alternate)
    if budget:
        fingerprint(budget)
        limits = run(work, "budget", budget, entry, original)
        if not limits or limits[-1] != "Shared depth and instruction limits OK":
            raise ValueError(f"unexpected budget results {limits}")
        print(*limits, sep="\n", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--budget", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.budget and not args.native:
        parser.error("--budget needs --native")
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-private-calls-"))
    try:
        verify(work, args.native.resolve(strict=True) if args.native else None,
               args.budget.resolve(strict=True) if args.budget else None)
    except BaseException:
        print("Retained inputs", work)
        raise
    if not args.output:
        shutil.rmtree(work)
