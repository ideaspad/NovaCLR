"""Run real stream-loaded MethodInfo targets and .NET 10 MethodBase.Invoke."""

import argparse
from collections import Counter
import hashlib
from pathlib import Path
import re
import shutil
import tempfile

from generations import compare
from verify import FX, INPUTS, build, fingerprint, run

MAIN = ("Ordinary", "Parameters", "Virtual", "Attempts", "Mixed", "Dynamic", "DynamicThrow",
        "Wrapped", "Missing", "Save", "Recall", "Drop")
BOUNDARY = ("Reject", "AfterReject", "Drop")
MISSING = ("Ordinary", "Virtual", "Dynamic", "DynamicThrow", "Drop")
# Release MethodDef and IL offset at the failing instruction, including the
# nested call in Drop -> Drain -> Count. A failure at another site is a bug.
SITES = {
    "Reject": ("Reject", "06000010", "IL_005D"),
    "Ordinary": ("Ordinary", "06000002", "IL_003C"),
    "Virtual": ("Virtual", "06000003", "IL_003F"),
    "Drop": ("Count", "0600000A", "IL_001E"),
}


def expected(name, x):
    if name in ("Ordinary", "Dynamic"):
        return x ^ 20
    if name == "Virtual":
        return x ^ 74
    if name == "Reject":
        return x ^ int(x < 0)
    return x ^ 15


def reference(work, caller, label, methods, *extra):
    wanted = ["\t".join([caller.stem, name, *(str(expected(name, x)) for x in INPUTS)])
              for name in methods]
    for tier in (0, 1):
        rows = run(work, f"{label}-{tier}", "dotnet", "--fx-version", FX, caller, *extra, tiered=tier)
        print(f"Microsoft .NET TieredCompilation={tier}", *rows, sep="\n", flush=True)
        if rows != [FX, *wanted]:
            raise ValueError(f"{label} disagrees with independent checks at tier={tier}")
    cases = work / f"{label}.tsv"
    cases.write_text("\n".join(rows[1:]) + "\n", encoding="utf-8", newline="\n")
    fingerprint(cases)
    return cases


def rejected(work, label, host, caller, rows, methods, failures, *images):
    args = [arg for image in images for arg in ("--load", image)]
    actual = run(work, label, host, *args, caller, rows, expected_exit=1)
    stderr = (work / f"{label}.err").read_text(encoding="utf-8").splitlines()
    refused = []
    passed = []
    for name in methods:
        if name not in failures:
            passed.append(f"PASS {caller.stem}::{name} {len(INPUTS)}")
            continue
        source, token, il = SITES[name]
        diagnostic = f"  invoke: 0x{token} {il}: {failures[name]} [{caller.name}!{caller.stem}.{source}]"
        for x in INPUTS:
            refused.append(f"{caller.stem}::{name} input={x} expected={expected(name, x)} actual=-2147483648 status=5")
            refused.append(diagnostic)
    passed.append(f"NovaCLR priority methods={len(methods)} rows={len(methods) * len(INPUTS)} exceptions=0")
    if actual != passed or stderr != refused:
        raise ValueError(f"unexpected failure or recovery in {label}")
    print(label, f"rejected {len(refused) // 2} rows, then recovered in the same process", flush=True)


def audit_trace(work, host, caller, cases, facade, core, original):
    raw = work / "calls.raw"
    linked = work / "calls.linked"
    output = run(work, "audit", host, "--load", facade, "--load", core, caller, cases, raw, linked)
    if output != (work / "native.out").read_text(encoding="utf-8").splitlines():
        raise ValueError("plain and audit hosts disagree")
    digest = hashlib.sha256(core.read_bytes()).hexdigest()
    application = hashlib.sha256(caller.read_bytes()).hexdigest()
    payload = hashlib.sha256(original.read_bytes()).hexdigest()
    events = Counter()
    entries = set()
    slots = set()
    sources = Counter()
    source, token, il = SITES["Drop"]
    drop = f"{caller.stem}::Drop"
    equality = []
    comparisons = []
    active = None
    dispatched = False
    for row in linked.read_text(encoding="utf-8").splitlines():
        fields = row.split("\t")
        if len(fields) == 9 and fields[0] == drop and fields[2:4] == [token, il]:
            if (fields[1] != application or fields[5] != digest or fields[7] != "System.String::op_Equality" or
                    not re.fullmatch("0A[0-9A-F]{6}", fields[4]) or not re.fullmatch("06[0-9A-F]{6}", fields[6])):
                raise ValueError("Count did not bind its equality call to CoreLib")
            equality.append((fields[4], fields[6], fields[8]))
        if len(fields) == 8 and fields[7] == "Tools.Transform::Mix":
            if fields[5] != payload:
                raise ValueError("foreign Worker selected for the Relay dependency")
            events["dependency"] += 1
        if len(fields) != 9 or fields[7] != "System.Reflection.MethodBase::Invoke":
            continue
        if fields[5] != digest:
            raise ValueError("wrong CoreLib target")
        if fields[8] == "service":
            slots.add(fields[6])
            if fields[1] == digest:
                if (active is None or dispatched or fields[0] != active[0] or fields[2] != active[6] or
                        fields[3] != "IL_0006" or fields[4] != fields[6]):
                    raise ValueError("service is not the virtual slot of the linked wrapper")
                dispatched = True
                events["wrapped"] += 1
            elif fields[1] == application and active is None and fields[4].startswith("0A"):
                sources[fields[0], fields[2], fields[3], fields[4]] += 1
                events["direct"] += 1
            else:
                raise ValueError("unexpected abstract slot caller")
        else:
            if fields[1] != application or not fields[4].startswith("0A"):
                raise ValueError("invalid source of the wrapper call")
            if fields[8] == "enter" and active is None:
                active = fields[:-1]
                dispatched = False
                sources[fields[0], fields[2], fields[3], fields[4]] += 1
            elif fields[8] in ("return", "unwind") and active == fields[:-1] and dispatched:
                active = None
            else:
                raise ValueError("unpaired reflection entry, dispatch or exit")
            entries.add(fields[6])
            events[fields[8]] += 1
    calls = Counter()
    members = {key[3] for key in sources}
    for row in raw.read_text(encoding="utf-8").splitlines():
        fields = row.split("\t")
        if (len(fields) == 6 and fields[:2] == [f"{caller.stem}::{source}", il] and
                fields[4:] == [drop, token]):
            comparisons.append((fields[2], fields[3]))
        if len(fields) == 6 and fields[3] in members:
            if fields[2] != "6F":
                raise ValueError("reflection source must use callvirt")
            calls[fields[0], fields[5], fields[1], fields[3]] += 1
    if active is not None or calls != sources:
        raise ValueError("reflection calls do not match the original IL trace")
    if not equality:
        raise ValueError("missing linked string equality in Drop")
    member, target, _ = equality[0]
    if (comparisons != [("28", member)] * len(INPUTS) or
            equality != [(member, target, "enter"), (member, target, "return")] * len(INPUTS)):
        raise ValueError("Count equality call and linked trace disagree")
    print(f"Drop -> Count {token} {il} {member} -> System.String::op_Equality {target}", flush=True)
    wanted = Counter(enter=90, wrapped=90, direct=10, unwind=25, dependency=10)
    wanted["return"] = 65
    if events != wanted or len(entries) != 1 or len(slots) != 1 or entries & slots:
        raise ValueError(f"unexpected managed reflection evidence {events}")
    print("MethodBase.Invoke", sorted(entries), sorted(slots), events, flush=True)


def budget_probe(work, original):
    probe = build(work, "budget-probe", "InvokeBudget", f"-p:Original={original}")
    fingerprint(probe)
    if set(probe.parent.glob("*.dll")) != {probe}:
        raise ValueError("the budget probe must load its embedded Worker")
    # Prepare checks lookup success. Both Invoke overloads call Walk(x),
    # which returns 1 at zero and adds 1 at each level of recursion.
    wanted = [FX, *(f"{x}\t{x + 1}\t{x + 1}\t{x + 1}" for x in (0, 8, 12))]
    for tier in (0, 1):
        rows = run(work, f"budget-reference-{tier}", "dotnet", "--fx-version", FX, probe, tiered=tier)
        if rows != wanted:
            raise ValueError(f"unexpected InvokeBudget result at tier={tier}: {rows}")
        print(f"InvokeBudget TieredCompilation={tier}", *rows, sep="\n", flush=True)
    return probe


def exercise(work, caller, original, alternate, relay, native, budget, audit):
    cases = reference(work, caller, "expected", MAIN)
    boundary = reference(work, caller, "boundary", BOUNDARY, "--boundary")
    if not native:
        budget_probe(work, original)
        return
    locations = [m[1] for s in run(work, "runtimes", "dotnet", "--list-runtimes")
                 if (m := re.fullmatch(r"Microsoft\.NETCore\.App " + re.escape(FX) + r" \[(.+)\]", s))]
    if len(locations) != 1:
        raise ValueError(f"expected one .NET {FX} runtime location")
    runtime = Path(locations[0]) / FX
    core = runtime / "System.Private.CoreLib.dll"
    facade = runtime / "System.Runtime.dll"
    for file in (native, core, facade):
        fingerprint(file)
    compare(work, "native", native, caller, cases, MAIN, facade, core)
    compare(work, "original", native, caller, cases, MAIN, original, facade, core)
    compare(work, "alternate", native, caller, cases, MAIN, core, alternate, facade, relay)
    rejected(work, "unsupported", native, caller, boundary, BOUNDARY,
             {"Reject": "unsupported private reflected signature"}, facade, core, alternate)
    rows = {row.split("\t")[1]: row for row in cases.read_text(encoding="utf-8").splitlines()}
    unbound = "unbound external method"
    missing = "assembly: missing identity"
    # With System.Runtime registered, Count's string equality follows the
    # forwarder to CoreLib. Repeat both delegate calls after that rejection.
    for label, images, methods, failures in (
            ("bare", (), MISSING, {"Ordinary": unbound, "Virtual": unbound}),
            ("facade", (facade,), MISSING + ("Dynamic", "DynamicThrow"),
             {"Ordinary": unbound, "Virtual": unbound, "Drop": missing}),
            ("core", (core,), MISSING, {"Ordinary": missing, "Virtual": missing})):
        subset = work / f"{label}.tsv"
        subset.write_text("".join(rows[name] + "\n" for name in methods), encoding="utf-8", newline="\n")
        rejected(work, label, native, caller, subset, methods, failures, *images)
    if budget:
        fingerprint(budget)
        probe = budget_probe(work, original)
        limits = run(work, "limits", budget, caller, facade, core, probe)
        if not limits or limits[-1] != "Verified reflection binding and budget limits":
            raise ValueError(f"unexpected budget or verification result {limits}")
        print(*limits, sep="\n", flush=True)
    if audit:
        fingerprint(audit)
        audit_trace(work, audit, caller, cases, facade, core, original)


def verify(work, native, budget, audit):
    original = build(work, "first", "Worker")
    alternate = build(work, "second", "Worker", "-p:Alternate=true")
    relay = build(work, "relay", "Relay", f"-p:Original={original}")
    caller = build(work, "entry", "InvokePrivate", f"-p:Original={original}",
                   f"-p:Replacement={alternate}", f"-p:Relay={relay}")
    for file in (original, alternate, relay, caller):
        fingerprint(file)
    if original.read_bytes() == alternate.read_bytes() or set(caller.parent.glob("*.dll")) != {caller}:
        raise ValueError("Worker payloads must differ and must not be beside the caller")
    exercise(work, caller, original, alternate, relay, native, budget, audit)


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
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-reflected-call-"))
    try:
        verify(work, *(p.resolve(strict=True) if p else None for p in (args.native, args.budget, args.audit)))
    except BaseException:
        print("Retained inputs", work)
        raise
    if not args.output:
        shutil.rmtree(work)
