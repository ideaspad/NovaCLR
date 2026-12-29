"""Compare the bcl-mixed and bcl-signed Priority captures, without rewriting either one.

Run from the repository root with --previous OLD_CAPTURE --capture NEW_CAPTURE
--report NEW_REPORT. To check a standalone pair of hosts before the full scan,
use --previous OLD_CAPTURE --probe PRIORITY_DIR (both stdout logs and TSV files).
Only the first form verifies the new frozen report. Both require actual host output.
"""
import argparse
from collections import Counter
from itertools import zip_longest
from pathlib import Path
import sys

sys.path.insert(0, str(Path.cwd() / "tools/compat/bcl_audit"))
sys.path.insert(0, str(Path.cwd() / "tests/compat/bcl_audit"))
import mixed_counts as mixed
import report
from frozen import reviewed_snapshot
from linked_events import parse_events, require
from mixed_returns import BITCAST, CORE_SHA, DEFINITIONS, NESTED_ONLY, SITES, check_graph
from test_mixed_delta import compare, prior_root, read, reject


# Derived before the migration from signed MemberRefs in the pinned Priority
# image, not from counts in the new capture. Each key is a CoreLib MethodDef.
# Values: caller MemberRef, visits, distinct physical sites, distinct test roots.
SIGNED = {
    "06000D49": ("0A00028E", 349, 24, 37),
    "06000D4B": ("0A00071E", 5921, 102, 138),
    "0600120F": ("0A002DC7", 326, 6, 22),
    "06001D97": ("0A002E06", 55, 2, 2),
}
# These MemberRefs are in Priority.dll, not CoreLib. A migration based on
# the handler family or a similar name would also change these calls.
KEEP = {
    "0A00071F": 55, "0A000720": 45, "0A000735": 34,  # reverse directions and HalfToInt16Bits
    "0A002E16": 10, "0A003500": 5,  # Half and NFloat IsNegative
    "0A00375D": 5, "0A00377F": 5, "0A0037A1": 5, "0A0037C3": 5,  # signed integers
    "0A002DCA": 1029, "0A002E09": 50, "0A002E14": 5, "0A0034FE": 5,  # IsNegativeInfinity
}


def method_name(token):
    return "::".join(DEFINITIONS[token][:2])


def events(edge):
    if edge[6] == BITCAST:
        yield edge + ("service",)
        return
    yield edge + ("enter",)
    # IsNegative calls the signed conversion. Each conversion uses its own
    # closed BitCast MethodSpec. The pinned graph is checked before replay.
    _, raw, _, target = SITES[edge[6], 1]
    child = (edge[0], CORE_SHA, edge[6], "IL_0001", raw, CORE_SHA, target, method_name(target))
    yield from events(child)
    yield edge + ("return",)


def dispatch(call, token):
    _, site, _, _, entry, caller = call
    return f"{method_name(token)}\t{site}\t20000\t{token}\t{entry}\t{caller}\n".encode()


def check_dispatch(old, new, call, token):
    expected = dispatch(call, token) if token else old
    require(new == expected, f"wrong dispatch for {call}")


def inventory(old):
    methods = mixed.declarations(6, None)
    require(SIGNED.keys() == NESTED_ONLY and SIGNED.keys() <= methods.keys(), "wrong previous roots")
    bindings, _ = mixed.bindings_for({token: methods[token] for token in SIGNED})
    visits, calls = mixed.direct_visits(old, bindings)
    roots = {call[4] for call in calls}
    require(len(calls) == 372 and len({(c[5], c[1]) for c in calls}) == 134 and len(roots) == 178,
            "wrong Priority call-site inventory")
    for token, (raw, count, sites, entries) in SIGNED.items():
        found = [call for call, target in calls.items() if target[0] == token]
        require({c[3] for c in found} == {raw} and sum(visits[c] for c in found) == count
                and len({(c[5], c[1]) for c in found}) == sites and len({c[4] for c in found}) == entries,
                f"wrong direct callers of {token}")
    return visits, {call: target[0] for call, target in calls.items()}, roots


def predict(old, new):
    visits, targets, roots = inventory(old)
    prior = read(old)
    require(len(prior) == 5623 and len(roots.intersection(r[0] for r in prior)) == 28, "prior root drift")
    frames = parse_events(prior)
    priority = report.digest(old / "Priority.dll")
    expected, negative = [], set()
    changed, kept = Counter(), Counter()
    pending = None
    with (old / "audit.tsv").open("rb") as before, (new / "audit.tsv").open("rb") as after:
        for number, (x, y) in enumerate(zip_longest(before, after), 1):
            if not x or not y:
                raise ValueError(f"dispatch length mismatch at row {number}")
            if pending is not None:
                token = targets.get(pending)
                _, site, _, raw, entry, caller = pending
                check_dispatch(x, y, pending, token)
                if raw not in negative:
                    # Revert one real migrated visit per target. For each control,
                    # substitute a managed call using that control's own caller.
                    fake = x if token else dispatch(pending, "06000D4B")
                    reject(check_dispatch, x, fake, pending, token)
                    negative.add(raw)
                if token:
                    changed[pending] += 1
                    root = (entry, priority, caller, site, raw, CORE_SHA, token, method_name(token))
                    expected.extend(events(root))
                else:
                    kept[raw] += 1
                pending = None
                continue
            if x != y:
                raise ValueError(f"unrelated dispatch changed at row {number}")
            if b"\t28\t0A" in x:
                call = tuple(x.decode().rstrip().split("\t"))
                if call in targets or call[3] in KEEP:
                    pending = call
            elif b"\t2000" in x and x.split(b"\t")[2] in (b"20000", b"20001"):
                # Retain the entire preceding typed tree (including any old
                # signed path inside Min) or group of legacy eight-column rows.
                expected.extend(prior_root(frames, priority))
    require(pending is None and next(frames, None) is None, "unconsumed prior events")
    require(number == 2912342 and changed == visits and kept == KEEP and
            negative == KEEP.keys() | {v[0] for v in SIGNED.values()}, "migration or control drift")
    print("PASS", number, "dispatches,", changed.total(), "replacements, 134 sites, 178 roots,",
          kept.total(), "retained visits across", len(kept), "controls")
    return expected


def controls(expected, actual):
    # Require structurally valid evidence for each mutation. This tests
    # source attribution, not rejection by the event parser or a file hash.
    count = 0

    def change(i, size, rows):
        nonlocal count
        sample = actual[:i] + rows + actual[i + size:]
        list(parse_events(sample))
        reject(compare, expected, sample)
        count += 1

    def locate(token, nested=False):
        return next(i for i, row in enumerate(actual) if row[-1] == "enter" and row[6] == token
                    and (row[1] == CORE_SHA) == nested)

    for token in SIGNED:
        i = locate(token)
        size = 3 if actual[i+1][-1] == "service" else 5
        change(i, size, [])
        change(i, 0, actual[i:i+size])
        change(i, size, [actual[i][:-1]])  # legacy row with no enter or BitCast
    for token, wrong in (("06000D49", "2B000237"), ("06000D4B", "2B00023B")):
        s = locate(token) + 1
        change(s, 1, [(*actual[s][:4], wrong, *actual[s][5:])])
        change(s, 1, [actual[s][:-1] + (event,) for event in ("enter", "return")])
    for token in ("0600120F", "06001D97"):
        i, j = locate(token), locate(token, True)
        change(i+1, 3, [])  # predicate returned without its signed child
        change(i+1, 3, [actual[i+1][:-1] + ("service",)])  # direct native shortcut
        change(j, 5, [])  # previous nested Min path removed
        change(i, 5, [(actual[j][0], *row[1:]) for row in actual[i:i+5]])
    i = locate("06000D4B")
    j = next(k for k, row in enumerate(actual) if row[1:] == actual[i][1:] and row[0] != actual[i][0])
    change(i, j+3-i, actual[j:j+3] + actual[i+3:j] + actual[i:i+3])
    for field, wrong in ((1, CORE_SHA), (2, "06000001"), (3, "IL_07FF"), (4, "0A00028E")):
        change(i, 3, [(*r[:field], wrong, *r[field+1:]) if pos != 1 else r
                      for pos, r in enumerate(actual[i:i+3])])
    return count


def verify(previous, new, capture=None, output=None):
    require(report.check_capture(previous) == 6, "expected bcl-mixed as previous input")
    old = previous / "priority"
    check_graph(report.Graph(previous / "scan.jsonl"), CORE_SHA)
    if capture:
        for name in ("Priority.dll", "cases.tsv", "trace.tsv"):
            require(report.digest(old / name) == report.digest(new / name), "changed " + name)
    else:
        require(report.digest(new / "plain.log") == report.digest(old / "audit.log"), "plain results changed")
    require(report.digest(new / "audit.log") == report.digest(old / "audit.log"), "audit results changed")
    archive = report.baseline.read_json(report.ARCHIVE / "priority-summary.json")
    results = [f"PASS {entry} 5" for entry in archive["entries"]]
    results.append("NovaCLR priority methods=7114 rows=35570 exceptions=0")
    require((new / "audit.log").read_text(encoding="utf-8").splitlines() == results, "incomplete audit run")
    expected, actual = predict(old, new), read(new)
    compare(expected, actual)
    list(parse_events(actual))
    raw = "".join("\t".join(row) + "\n" for row in expected).encode()
    require((new / "managed.tsv").read_bytes() == raw, "managed record encoding drift")
    require(len(actual) == 26338 and Counter(r[-1] for r in actual if len(r) == 9) ==
            {"enter": 9651, "return": 9625, "service": 6969, "unwind": 26, "throw": 12},
            "wrong event totals")
    mutations = controls(expected, actual)
    if capture:
        require(report.check_capture(capture) == 7, "expected bcl-signed capture")
        folder, summary = reviewed_snapshot(output / "ledger.csv")
        require(folder.name == "bcl-signed" and (output / "summary.json").read_bytes() ==
                (folder / "summary.json").read_bytes(), "wrong report")
        for name, sha in summary["hashes"].items():
            require(report.digest(output / name) == sha, "report drift " + name)
    print("PASS", len(actual), "managed rows, 4 native reversions,", len(KEEP), "control substitutions,",
          mutations, "managed mutations,", "frozen report" if capture else "standalone host logs only")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--previous", required=True, type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--probe", type=Path)
    mode.add_argument("--capture", type=Path)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    if bool(args.capture) != bool(args.report):
        parser.error("--capture and --report must be used together")
    try:
        verify(args.previous, args.probe or args.capture / "priority", args.capture, args.report)
    except (ValueError, OSError, KeyError) as error:
        sys.exit(f"REJECT {error}")
