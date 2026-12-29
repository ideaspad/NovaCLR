"""Replay ListPredicate.cs against the pinned x64 .NET 10.0.14 and two NovaCLR hosts.

Use --hosts HOSTS --runtime FX --out NEW. Optional --baseline uses the Z47 pair.
--binding runs the standalone list_predicate_binding client. --ablated checks
both hosts after removing the old predicate and reverse search registrations.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add import COLLECTIONS
from list_add_linked import reference
from migration import require


LIST = "System.Collections.Generic.List`1::"
ARRAY = "System.Array::LastIndexOf"
INVOKE = "System.Predicate`1::Invoke"
ROOTS = {
    "I": ("0600A467", LIST + "FindIndex"), "J": ("0600A468", LIST + "FindIndex"),
    "K": ("0600A469", LIST + "FindIndex"), "L": ("0600A46B", LIST + "FindLastIndex"),
    "M": ("0600A46C", LIST + "FindLastIndex"), "N": ("0600A46D", LIST + "FindLastIndex"),
    "E": ("0600A464", LIST + "Exists"), "T": ("0600A48B", LIST + "TrueForAll"),
    "F": ("0600A465", LIST + "Find"), "G": ("0600A46A", LIST + "FindLast"),
    "R": ("0600A480", LIST + "RemoveAll"), "X": ("0600A47B", LIST + "LastIndexOf"),
    "Y": ("0600A47C", LIST + "LastIndexOf"), "Z": ("0600A47D", LIST + "LastIndexOf"),
    "A": ("060002D3", ARRAY), "B": ("060002D4", ARRAY), "C": ("060002D5", ARRAY),
}
PATHS = {
    "Scan": "IJK", "ReverseScan": "LMN", "Boolean": "ET", "Values": "FGFG", "Empty": "ILRTE",
    "Compact": "RR", "Partial": "R", "ReenterRemove": "R", "ReenterFind": "I", "ReenterNested": "IIII",
    "ReenterShrink": "I", "Multi": "I", "BadStart": "J", "BadCount": "K", "NullMatch": "R",
    "ReverseNull": "N", "NullList": "", "UserThrow": "I", "MatchThrow": "I", "RangeThrow": "M",
    "ReverseValue": "XYZ", "ReverseArray": "ABC", "ReverseEmpty": "XYZA", "ReverseBounds": "Y",
    "ReverseNegative": "Z", "ReverseCount": "Z", "ReverseBeyond": "Z", "ReverseHigh": "Z", "ReverseArrayNull": "B",
}
FAULTS = {
    "BadStart": ("06002458", "IL_0007"), "BadCount": ("0600245A", "IL_0008"),
    "NullMatch": ("06002473", "IL_000B"), "ReverseNull": ("06002473", "IL_000B"),
    "MatchThrow": ("06002473", "IL_000B"), "RangeThrow": ("06002459", "IL_0007"),
    "ReverseBounds": ("06002452", "IL_0008"), "ReverseNegative": ("06002455", "IL_0009"),
    "ReverseCount": ("06002476", "IL_0007"), "ReverseBeyond": ("06002476", "IL_0007"),
    "ReverseHigh": ("06002476", "IL_0007"), "ReverseArrayNull": ("06002473", "IL_000B"),
    "ReenterShrink": ("0600A469", "IL_003C"),
}
SITES = {
    ("0600A469", "IL_0041"), ("0600A46D", "IL_0051"), ("0600A465", "IL_001B"),
    ("0600A46A", "IL_0022"), ("0600A480", "IL_0028"), ("0600A480", "IL_005A"), ("0600A48B", "IL_001B"),
}
SCALAR = [
    ("060002D5", "IL_003F", "2B000054", "06008110", "service"),
    ("060002D5", "IL_00CA", "2B000030", "06007BA9", "service"),
    ("060002D5", "IL_00CF", "2B00005C", "06008362", "service"),
    ("060002D5", "IL_00D6", "2B000037", "06008363", "service"),
    ("060002D5", "IL_00DC", "2B00005D", "06008369", "service"),
    ("060002D5", "IL_00E2", "2B00006C", "06001EE9", "enter"),
    ("06001EE9", "IL_0003", "2B000538", "06001EEB", "enter"),
    ("06001EEB", "IL_0000", "06004F37", "06004F37", "service"),
]


def reverse_path(events, should_search):
    path = [(e.row[2], e.row[3], e.row[4], e.row[6], e.event) for e in events
            if e.event in ("enter", "service") and e.row[2] in ("060002D5", "06001EE9", "06001EEB")]
    if not should_search:
        require(not path, "reverse search after a guard")
        return 0
    require(path[:len(SCALAR)] == SCALAR, "wrong reverse search path")
    body = path[len(SCALAR):]
    require(len(body) % 3 == 0, "partial reverse comparison")
    for i in range(0, len(body), 3):
        a, b, c = body[i:i + 3]
        require(a[0] == b[0] == c[0] == "06001EEB" and
                a[2:] == ("2B000509", "06008366", "service") and
                b[2:] == ("0A000135", "0600169B", "enter") and
                c[2:] == ("0A000986", "06001F16", "enter"), "wrong reverse comparison")
    return len(body) // 3


def replay(hosts, fx, out, caller, rows, label):
    observed, dispatch, frames = capture(hosts, fx, out, caller, label, tuple(PATHS), rows)
    log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
    for name, values in rows.items():
        for x, expected in zip(INPUTS, values, strict=True):
            wanted = (-2147483648, 6) if name.endswith("Throw") else (expected, 0)
            require(observed[name, x] == wanted, f"{label} {name}({x}) wrong result")
    for source in (
        "0x06000004 IL_0015: System.InvalidOperationException [ListPredicate.dll!Entry.Stop]",
        "System.ArgumentNullException [ListPredicate.dll!Entry.MatchThrow] origin=0x06002473 IL_000B",
        "System.ArgumentOutOfRangeException [ListPredicate.dll!Entry.RangeThrow] origin=0x06002459 IL_0007",
    ):
        require(log.count(source) == len(INPUTS), "wrong exception source")
    pending = [(name, code) for name, path in PATHS.items() for _ in INPUTS for code in path]
    active = [f for f in frames if f.row[6:] in ROOTS.values()]
    caller_id = digest(caller)
    before = Counter()
    after = Counter()
    listeners = Counter()
    seen = Counter()
    comparisons = 0
    for frame, (name, code) in zip(active, pending, strict=True):
        row = frame.row
        entry, _, method, pc, operand, _, token, target = row
        require(row[:2] == ("Entry::" + name, caller_id) and row[5:] == (CORE, *ROOTS[code]),
                "wrong predicate root " + name)
        require(operand.startswith("2B" if code in "ABC" else "0A"), "wrong caller operand")
        exceptional = name in FAULTS or name in ("Partial", "UserThrow")
        require(frame.outcome == ("unwind" if exceptional else "return"), "wrong outcome " + name)
        before[pc, "28" if code in "ABC" else "6F", operand, entry, method] += 1
        after[target, pc, "20001" if exceptional else "20000", token, entry, method] += 1
        events = list(frame.events())[1:-1]
        thrown = [e.row[2:4] for e in events if e.event == "throw"]
        require(thrown == ([FAULTS[name]] if name in FAULTS else []), "wrong CoreLib throw " + name)
        comparisons += reverse_path(events, name in ("ReverseArray", "ReverseValue"))
        callbacks = []
        for event in events:
            e = event.row
            require(e[:2] == (entry, CORE), "foreign CoreLib event")
            if event.event.startswith("callback"):
                require(e[5] == caller_id and e[2:4] in SITES and e[4] == "0A00202D", "wrong callback identity")
                if event.event == "callback":
                    callbacks.append(e[7].split("::")[1])
                    listeners[name, callbacks[-1]] += 1
            else:
                require(e[5] == CORE, "wrong framework image")
                if e[6] == "06000BDD":
                    require(e[2:4] in SITES and e[4] == "0A00202D" and e[7] == INVOKE and event.event == "service",
                            "wrong predicate service")
            seen[e[6], event.event] += 1
        failed = [e.row[7] for e in events if e.event == "callback-unwind"]
        require(failed == (["Entry::Stop"] if name in ("Partial", "UserThrow") else []), "wrong callback fault")
        if name == "Multi":
            require(callbacks == ["Even", "Three"] * 3, "wrong listener order")
    require(listeners == {
        ("Scan", "Three"): 30, ("ReverseScan", "Three"): 35, ("Boolean", "Three"): 15,
        ("Values", "Even"): 15, ("Values", "Reject"): 40, ("Compact", "Even"): 35,
        ("Compact", "Reject"): 35, ("Partial", "Stop"): 15, ("UserThrow", "Stop"): 5,
        ("Multi", "Even"): 15, ("Multi", "Three"): 15, ("ReenterRemove", "Grow"): 25,
        ("ReenterFind", "Replace"): 15, ("ReenterNested", "Nested"): 15, ("ReenterNested", "Three"): 45,
        ("ReenterShrink", "Shrink"): 5,
    }, "wrong predicate visits")
    require(seen["06000BDD", "service"] == sum(listeners.values()) - 15 and comparisons == 76 and
            seen["06001EEB", "enter"] == 30 and seen["06008134", "service"] == 10, "wrong helper totals")
    actual = Counter(tuple(r) for r in dispatch if r[2] in ("20000", "20001") and (r[3], r[0]) in ROOTS.values())
    sites = Counter(tuple(r[1:]) for r in dispatch if r[2] in ("6F", "28"))
    require(after == actual and not (before - sites), "wrong callsite observations")
    require(not any(r[2] == "10045" or (r[2] == "100B8" and r[3] in NATIVE) for r in dispatch),
            "old predicate or reverse search body executed")
    print(f"PASS {label} normal=130 unhandled=15 roots={len(active)} callbacks={sum(listeners.values())} "
          f"reverse_comparisons={comparisons}")


NATIVE = {"00000015", "0000002D", "0000002E", "00000030", "00000031", "00000032", "00000033", "00000034"}


def verify_fields(hosts, fx, out):
    names = ("Instance", "Escape", "StaticField", "FieldAddress", "Filter")
    source = Path(__file__).with_name("ListPredicateFields.cs").read_text(encoding="utf-8")
    caller, rows = reference(out, "ListPredicateFields", source, names)
    observed, _, frames = capture(hosts, fx, out, caller, "fields", names, rows)
    for name, values in rows.items():
        for x, expected in zip(INPUTS, values, strict=True):
            blocked = name in ("StaticField", "FieldAddress")
            wanted = (-2147483648, 5) if blocked else (expected, 0)
            require(observed[name, x] == wanted, "field projection drift " + name)
    log = (out / "fields.priority_plain.log").read_text(encoding="utf-8")
    for reason, count in (("list field belongs to another invocation", 0),
                          ("unsupported typed slot", 5), ("unsupported List<Int32> field", 5)):
        require(log.count(reason) == count, "wrong field refusal " + reason)
    require(sum(event.row[7] == "Entry+Holder::Accept" and event.event == "callback"
                for frame in frames for event in frame.events()) == 10, "wrong instance target")
    # The filter reads the partially compacted list before the listener unwinds.
    raw = (out / "fields.managed.tsv").read_text(encoding="utf-8")
    calls = [line.split("\t") for line in raw.splitlines() if line.startswith("Entry::Filter\t")]
    chain = [(r[6], r[8]) for r in calls if r[6] in ("06000007", "0600A44B", "0600A445", "0600A480")]
    require(chain == [
        ("0600A480", "enter"), ("06000007", "callback"), ("06000007", "callback-return"),
        ("06000007", "callback"), ("06000007", "callback-return"), ("06000007", "callback"),
        ("0600A44B", "enter"), ("0600A44B", "return"), ("0600A445", "enter"), ("0600A445", "return"),
        ("06000007", "callback-unwind"), ("0600A480", "unwind"),
    ] * len(INPUTS), "wrong first pass filter order")
    print("PASS field values=15 refusals=10 (static/address) filters=5")


def verify(hosts, runtime, out, baseline=None, ablated=None, binding=None):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in fx), "framework drift")
    source = Path(__file__).with_name("ListPredicate.cs").read_text(encoding="utf-8")
    caller, rows = reference(out, "ListPredicate", source, tuple(PATHS))
    if baseline:
        observed, trace, frames = capture(baseline, fx, out, caller, "baseline", tuple(PATHS), rows)
        old = Counter((r[2], r[3]) for r in trace)
        require(sum(old["100B8", op] for op in NATIVE) == 195 and old["10045", "00000000"] == 25 and
                not any(f.row[6:] in ROOTS.values() for f in frames), "unexpected native baseline")
        for name in ("ReenterRemove", "ReenterFind", "ReenterNested", "ReenterShrink"):
            require(all(observed[name, x] == (-2147483648, 5) for x in INPUTS), "expected old field refusal")
        for name in FAULTS:
            if not name.endswith("Throw") and name != "ReenterShrink":
                require(all(observed[name, x] == (-1, 0) for x in INPUTS), "expected wrong exception details")
        print("PASS baseline field refusals=20 wrong exception details=50")
    replay(hosts, fx, out, caller, rows, "normal")
    replay(hosts, fx[::-1], out, caller, rows, "reverse")
    if ablated:
        replay(ablated, fx, out, caller, rows, "ablated")
        for suffix in ("dispatch.tsv", "managed.tsv", "priority_plain.log", "bcl_audit_host.log"):
            require((out / ("normal." + suffix)).read_bytes() == (out / ("ablated." + suffix)).read_bytes(),
                    "ablation drift " + suffix)
        print("PASS identical logs without native predicate and reverse search registrations")
    verify_fields(hosts, fx, out)
    if binding:
        matrix = out / "matrix.tsv"
        with matrix.open("wb") as stream:
            process = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller, "matrix"],
                                     stdout=stream, stderr=subprocess.PIPE, timeout=240, check=True)
        require(digest(Path(process.stderr.decode().strip())) == CORE, "matrix CoreLib mismatch")
        runs = subprocess.run([binding, matrix, runtime / "System.Private.CoreLib.dll"], capture_output=True,
                              timeout=300)
        (out / "binding.log").write_bytes(runs.stdout + runs.stderr)
        require(not runs.returncode and b"PASS snapshots=2030" in runs.stdout, "inspect binding.log")
        print(runs.stdout.decode("utf-8").strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out", "baseline", "ablated", "binding"):
        parser.add_argument("--" + key, type=Path, required=key in ("hosts", "runtime", "out"))
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.baseline, args.ablated, args.binding)
