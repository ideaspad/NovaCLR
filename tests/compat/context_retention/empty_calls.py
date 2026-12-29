"""Compare Array.Empty<T> static initialization, identity and DynamicInvoke with .NET 10."""

import argparse
from collections import Counter
import hashlib
from pathlib import Path
import re
import shutil
import tempfile

from generations import compare
from verify import FX, INPUTS, build, fingerprint, run

METHODS = ("Bare", "Fresh", "Identity", "Closed", "Save", "Read", "Drop", "Stored", "Invoke", "Private")
BOUNDARY = ("Save", "Wrong", "Read", "Drop", "Fresh")
MISSING = ("Bare", "Invoke", "Private", "Fresh")


def expected(method, x):
    return x if method in ("Bare", "Wrong") else x ^ 15


def reference(work, caller):
    methods = (*METHODS, "Wrong")
    wanted = ["\t".join([caller.stem, name, *(str(expected(name, x)) for x in INPUTS)])
              for name in methods]
    for tier in (0, 1):
        rows = run(work, f"reference-{tier}", "dotnet", "--fx-version", FX, caller, tiered=tier)
        print(f"Microsoft .NET TieredCompilation={tier}", *rows, sep="\n", flush=True)
        if rows != [FX, *wanted]:
            raise ValueError(f"unexpected array identity, GC or invocation result for tier {tier}")
    measured = dict(zip(methods, rows[1:]))
    for label, order in (("expected", METHODS), ("boundary", BOUNDARY), ("missing", MISSING)):
        path = work / f"{label}.tsv"
        path.write_text("".join(measured[name] + "\n" for name in order), encoding="utf-8", newline="\n")
        fingerprint(path)


def rejected(work, label, native, caller, rows, methods, bad, *images):
    args = [word for image in images for word in ("--load", image)]
    actual = run(work, label, native, *args, caller, work / rows, expected_exit=1)
    stderr = (work / f"{label}.err").read_text(encoding="utf-8").splitlines()
    failures = []
    for method in bad:
        for x in INPUTS:
            value = expected(method, x)
            sentinel = 2147483647 if value == -2147483648 else -2147483648
            failures.append(f"{caller.stem}::{method} input={x} expected={value} actual={sentinel} status=5")
    passed = [f"PASS {caller.stem}::{method} {len(INPUTS)}" for method in methods if method not in bad]
    passed.append(f"NovaCLR priority methods={len(methods)} rows={len(methods) * len(INPUTS)} exceptions=0")
    if actual != passed or stderr[::2] != failures or len(stderr) != 2 * len(failures):
        raise ValueError(f"unexpected rejection or same-process recovery for {label}")
    print(label, len(failures), "rejected with untouched output, then recovered", flush=True)


def audit_trace(work, host, caller, facade, core):
    raw = work / "calls.raw"
    linked = work / "calls.linked"
    actual = run(work, "audit", host, "--load", facade, "--load", core, caller, work / "expected.tsv", raw, linked)
    if actual != (work / "ordinary.out").read_text(encoding="utf-8").splitlines():
        raise ValueError("audit and ordinary hosts disagree")
    app = hashlib.sha256(caller.read_bytes()).hexdigest()
    digest = hashlib.sha256(core.read_bytes()).hexdigest()
    calls = Counter()
    for row in raw.read_text(encoding="utf-8").splitlines():
        fields = row.split("\t")
        if len(fields) == 6 and fields[2] == "28" and fields[3].startswith("2B"):
            calls[fields[0], fields[5], fields[1], fields[3]] += 1
    stack = []
    sites = Counter()
    initializations = Counter()
    previous = Counter()
    entries, initializers = set(), set()
    factory = "System.Array::Empty"
    constructor = "System.Array+EmptyArray`1::.cctor"
    for row in linked.read_text(encoding="utf-8").splitlines():
        fields = row.split("\t")
        if len(fields) != 9 or fields[7] not in (factory, constructor):
            continue
        if fields[5] != digest or not fields[6].startswith("06"):
            raise ValueError("missing original CoreLib definition")
        if fields[8] == "return" and stack and fields[:-1] == stack[-1]:
            stack.pop()
            continue
        if fields[8] != "enter":
            raise ValueError("unexpected initializer or factory return")
        if fields[7] == factory:
            if stack or fields[1] != app or not fields[4].startswith("2B"):
                raise ValueError("invalid array factory caller")
            entries.add(fields[6])
            sites[fields[0], fields[2], fields[3], fields[4]] += 1
            previous[fields[4]] += 1
        else:
            if (len(stack) != 1 or stack[0][0] != fields[0] or fields[1] != digest or
                    fields[2] != stack[0][6] or fields[3] != "IL_0000" or not fields[4].startswith("0A")):
                raise ValueError("initializer is not the static load of this factory")
            closed = stack[0][4]
            if previous[closed] != 1:
                raise ValueError("initializer repeated or delayed past the first static read")
            initializations[closed] += 1
            initializers.add(fields[6])
        stack.append(fields[:-1])
    if (stack or sites != calls or sorted(previous.values()) != [10, 60] or
            initializations != Counter({token: 1 for token in previous}) or
            len(entries) != 1 or len(initializers) != 1 or entries & initializers):
        raise ValueError(f"incomplete array factory trace {previous} {initializations}")
    print("Array.Empty", sorted(entries), previous, "initializers", sorted(initializers), initializations, flush=True)


def exercise(work, caller, worker, native, budget, audit):
    reference(work, caller)
    if not native:
        return
    locations = [match[1] for row in run(work, "runtimes", "dotnet", "--list-runtimes")
                 if (match := re.fullmatch(r"Microsoft\.NETCore\.App " + re.escape(FX) + r" \[(.+)\]", row))]
    if len(locations) != 1:
        raise ValueError(f"expected one Microsoft.NETCore.App {FX} runtime")
    runtime = Path(locations[0]) / FX
    facade = runtime / "System.Runtime.dll"
    core = runtime / "System.Private.CoreLib.dll"
    for path in (native, facade, core):
        fingerprint(path)
    compare(work, "ordinary", native, caller, work / "expected.tsv", METHODS, facade, core)
    compare(work, "registered", native, caller, work / "expected.tsv", METHODS, core, worker, facade)
    rejected(work, "different", native, caller, "boundary.tsv", BOUNDARY, ("Wrong",), facade, core)
    for label, images in (("none", ()), ("facade", (facade,)), ("core", (core,))):
        rejected(work, label, native, caller, "missing.tsv", MISSING, MISSING[:-1], *images)
    if budget:
        fingerprint(budget)
        rows = run(work, "budget", budget, "--empty", caller, facade, core)
        if not rows or rows[-1] != "Verified closed array factory, interrupted initialization and retry":
            raise ValueError(f"invalid array factory budget evidence {rows}")
        print(*rows, sep="\n", flush=True)
    if audit:
        fingerprint(audit)
        audit_trace(work, audit, caller, facade, core)


def verify(work, native, budget, audit):
    worker = build(work, "worker", "Worker")
    caller = build(work, "entry", "EmptyCalls", f"-p:Original={worker}")
    for path in (worker, caller):
        fingerprint(path)
    if set(caller.parent.glob("*.dll")) != {caller}:
        raise ValueError("the worker must only be embedded in the caller")
    exercise(work, caller, worker, native, budget, audit)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--budget", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if (args.budget or args.audit) and not args.native:
        parser.error("--budget and --audit need --native")
    work = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="novaclr-array-factory-"))
    work.mkdir(parents=True, exist_ok=True)
    try:
        verify(work, *(p.resolve(strict=True) if p else None for p in (args.native, args.budget, args.audit)))
    except BaseException:
        print("Retained inputs", work)
        raise
    if not args.output:
        shutil.rmtree(work)
