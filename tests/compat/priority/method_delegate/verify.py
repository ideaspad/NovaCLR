"""Compare MethodInfo.CreateDelegate with .NET and replay original CoreLib frames."""

import argparse
from collections import Counter
from contextlib import closing
from hashlib import sha256
from itertools import zip_longest
import json
from pathlib import Path
import subprocess
import sys
import tempfile

# Use the checkout's PE reader, virtual dispatch checks and strict event parser.
ROOT = Path(__file__).resolve().parents[4]
sys.path[:0] = [str(ROOT / name / "compat/bcl_audit") for name in ("tools", "tests")]
from priority_joint import CORE_SHA, Image, Replay, check
from priority_virtual_calls import verifies_slot
from joint_stream import OUTCOME, actual_visit, fields
from linked_events import LinkedFrame


SDK = "10.0.403"
FX = "10.0.14"
INPUTS = (0, 1, -1, -(1 << 31), (1 << 31) - 1)
ROOTS = {
    "Simple": ("0600874B",),
    "Generic": ("060088D7",),
    "Closed": ("0600874C",),
    "Bound": ("060088D8",),
    "Lookup": ("060088D8",),
    "WrongType": ("0600874B",),
    "MissingType": ("0600874B",),
    "Mismatch": ("060088D7", "060088D8"),
}
# Exact callvirt sites in the pinned CoreLib. Independently prove overriding
# signatures and ancestry or the explicit MethodImpl before parsing the stream.
SLOTS = {
    ("06008170", "IL_000A", "06000B0D"): ("060008C0", 40),
    ("0600049D", "IL_0011", "0600077E"): ("06008720", 35),
    ("060088D7", "IL_000B", "060088D5"): ("0600874B", 10),
    ("060088D8", "IL_000C", "060088D6"): ("0600874C", 15),
}


def run(work, *command):
    proc = subprocess.run(command, cwd=work, capture_output=True, timeout=180)
    check(not proc.returncode and not proc.stderr, (proc.stdout + proc.stderr).decode("utf8", "replace"))
    return proc.stdout.decode("utf8").splitlines()


def prepare(work):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    dll = work / "MethodFactory.dll"
    libraries = ("System.Runtime", "System.Console", "System.Collections", "System.Reflection")
    run(work, "dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
        "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+", "-target:exe",
        f"-out:{dll}", *(f"-r:{refs / (lib + '.dll')}" for lib in libraries),
        Path(__file__).with_name("Factory.cs").resolve())
    framework = {"name": "Microsoft.NETCore.App", "version": FX}
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": framework}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, dll)
    values = "\t".join(str(x ^ 27) for x in INPUTS)
    check(rows == [f"MethodFactory\t{name}\t{values}" for name in ROOTS], "unexpected Microsoft reference")
    cases = work / "cases.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    return dll, cases, sdk.parent / "shared/Microsoft.NETCore.App" / FX


def checked_slots(core):
    interfaces = {core.row(9, n + 1) for n in range(core.counts[9])}
    implementations = {core.row(25, n + 1) for n in range(core.counts[25])}
    calls = {}
    for site, (target, count) in SLOTS.items():
        check(core.site(*site)[0].startswith("6f"), "expected physical callvirt")
        verifies_slot(core, site[2], target, interfaces, implementations)
        calls[core.sha, *site, core.sha, target, core.method(target).full_name] = count
    return calls


def routes(path, app):
    previous = None
    with path.open("rb") as stream:
        for raw in stream:
            route = fields(raw, 6)
            if route[2] in OUTCOME:
                check(previous is not None, "orphan managed dispatch")
                actual_visit(app, previous, route)
                yield previous, route
            previous = route


# In the two exception handlers, comparing ParamName with "delegateType"
# now executes String.op_Equality in CoreLib. These are separate public IL
# roots after the failed factories, with their own disjoint service budget.
PARAMETER_SITES = {"MethodFactory::WrongType": "IL_002D", "MethodFactory::MissingType": "IL_0024"}
STRING_EQUALITY = "06000989"
# Only the first Mismatch factory unwinds. Its bound retry must return.
UNWIND_SITES = {
    ("MethodFactory::WrongType", "0600874B"): ("0600874D", "IL_003C"),
    ("MethodFactory::MissingType", "0600874B"): ("06000C9D", "IL_0006"),
    ("MethodFactory::Mismatch", "060088D7"): ("0600874D", "IL_0053"),
}


def comparison_calls():
    # Ordered call sites of the pinned .NET 10.0.14 bodies. Check each
    # physical operand and its destination independently against the PE.
    yield STRING_EQUALITY, "IL_0002"  # Equals
    for offset in ("IL_000D", "IL_0013", "IL_001E"):
        yield "06000987", offset  # Length twice, then EqualsHelper
    for offset in ("IL_0001", "IL_0007"):
        yield "0600096D", offset  # GetRawStringDataAsUInt8
        yield "060009C0", "IL_0006"  # Unsafe.As
    yield "0600096D", "IL_000D"  # Length
    yield "0600096D", "IL_0015"  # SequenceEqual
    for offset in ("IL_0073", "IL_0080", "IL_01C4"):
        yield "06001E9E", offset  # AreSame, two hardware feature checks
    # Twelve UTF-16 characters. On x64 two iterations precede the tail pair.
    for offset in ("IL_0215", "IL_021D") * 2 + ("IL_0238", "IL_0240"):
        yield "06001E9E", offset  # LoadNUInt
        yield "06001EA5", "IL_0002"  # AddByteOffset
        yield "06001EA5", "IL_0007"  # ReadUnaligned


def check_comparison(app, core, replay, tree, prior, pending):
    entry, _, _, site, operand, _, token, name = tree.row
    check(entry == pending and site == PARAMETER_SITES[pending] and prior[0] == entry and
          prior[2] == "28" and operand.startswith("0A") and token == STRING_EQUALITY and
          name == "System.String::op_Equality" and tree.outcome == "return",
          "missing or misplaced ParamName comparison")
    parent, _, _ = app.row(10, int(operand[2:], 16))
    check((parent & 7) == 1, "expected String TypeRef")
    _, owner, namespace = app.row(1, parent >> 3)
    check((app.string(namespace), app.string(owner)) == ("System", "String") and
          app.reference(operand) == core.reference(token), "wrong comparison signature")

    calls, events, services = [], Counter(), Counter()
    for item in tree.events():
        row, kind = item.row, item.event
        check(row[5] == core.sha, "unexpected comparison image")
        replay.classify(row, kind, True)
        events[kind] += 1
        if row == tree.row or kind == "return":
            continue
        check(row[1] == core.sha and kind in ("enter", "service"), "unexpected comparison edge")
        calls.append(row[2:4])
        target = row[4]
        if target.startswith("2B"):
            coded, _ = core.row(43, int(target[2:], 16))
            check((coded & 1) == 0, "expected local Unsafe MethodSpec")
            target = f"06{coded >> 1:06X}"
        check(target == row[6], "wrong comparison call target")
        if kind == "service":
            services[target] += 1
    check(calls == list(comparison_calls()), "wrong comparison IL path")
    check(services == {"06008362": 2, "06008368": 1, "06004F37": 2, "06008367": 6, "06008379": 6},
          "wrong comparison services")
    check(events == {"enter": 15, "return": 15, "service": 17}, "wrong comparison event coverage")


def audit(work, app, core):
    slots = checked_slots(core)
    replay = Replay(app, {app.sha: app, core.sha: core}, virtual_calls=slots)
    expected = [(f"MethodFactory::{name}", token) for name, tokens in ROOTS.items()
                for _ in INPUTS for token in tokens]
    seen, overrides, events, services, faults = [], Counter(), Counter(), Counter(), Counter()
    pending = None
    comparisons = Counter()
    with (work / "managed.tsv").open("rb") as stream:
        for route, trace in zip_longest(routes(work / "dispatch.tsv", app), replay.parsed(stream)):
            check(route and trace, "unpaired entry")
            prior, dispatch = route
            tree, _ = trace
            check(isinstance(tree, LinkedFrame), "missing typed root")
            name, site, status, token, entry, caller = dispatch
            check(tree.row == (entry, app.sha, caller, site, prior[3], core.sha, token, name) and
                  tree.outcome == OUTCOME[status], "wrong physical root")
            if pending is not None:
                check_comparison(app, core, replay, tree, prior, pending)
                comparisons[pending] += 1
                pending = None
                continue
            expected_fault = UNWIND_SITES.get((entry, token))
            check(tree.outcome == ("unwind" if expected_fault else "return"), "unexpected factory outcome")
            if entry in PARAMETER_SITES:
                check(expected_fault, "ParamName read without a factory exception")
                pending = entry
            seen.append((entry, token))
            for item in tree.events():
                row, kind = item.row, item.event
                check(row[5] == core.sha, "unexpected target image")
                replay.classify(row, kind, True)
                events[kind] += 1
                if kind == "enter" and row[1:] in slots:
                    overrides[row[1:]] += 1
                if kind == "service":
                    services[row[6]] += 1
                if kind == "throw":
                    check(core.method(row[2]).code[int(row[3][3:], 16)] == 0x7a, "expected throw instruction")
                    check(row[2:4] == expected_fault, "wrong exception path for factory")
                    faults[row[2], row[3]] += 1
    check(pending is None and comparisons == {entry: len(INPUTS) for entry in PARAMETER_SITES},
          "incomplete exception parameter comparisons")
    check(seen == expected and overrides == slots, "factory or override coverage changed")
    check(faults == {("0600874D", "IL_003C"): 5, ("06000C9D", "IL_0006"): 5, ("0600874D", "IL_0053"): 5},
          "wrong exception path")
    check(services == {"0600835F": 140, "06000717": 35, "06008361": 35, "060004C8": 35, "06001F56": 15},
          "wrong allocation, binding, resource or intrinsic edge")
    check(events == {"enter": 1650, "return": 1605, "service": 260, "unwind": 45, "throw": 15},
          "wrong call coverage")
    print(f"ParamName String.op_Equality roots={sum(comparisons.values())}")
    print(f"MethodInfo.CreateDelegate roots={len(seen)} events={sum(events.values())} overrides={sum(overrides.values())}")


def verify(work, native):
    dll, cases, runtime = prepare(work)
    core = runtime / "System.Private.CoreLib.dll"
    rows = run(work, native, "--load", core, "--load", runtime / "System.Runtime.dll", dll, cases,
               work / "dispatch.tsv", work / "managed.tsv")
    check(rows == [f"PASS MethodFactory::{name} 5" for name in ROOTS] +
          ["NovaCLR priority methods=8 rows=40 exceptions=0"], "incomplete NovaCLR execution")
    with closing(Image(dll, sha256(dll.read_bytes()).hexdigest())) as app, closing(Image(core, CORE_SHA)) as framework:
        audit(work, app, framework)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--audit", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="method-delegate-") as folder:
        verify(Path(folder), args.audit.resolve(strict=True))
