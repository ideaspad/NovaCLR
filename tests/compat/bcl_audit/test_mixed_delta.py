"""Check the real bcl-scale to bcl-mixed Priority delta and reject in-memory substitutions.

From the repository root, run with --previous OLD_CAPTURE --capture NEW_CAPTURE --report NEW_REPORT.
These are full verify.py capture and report directories. No input file is modified.
"""
import argparse
from collections import Counter
from itertools import zip_longest
from pathlib import Path
import sys

sys.path.insert(0, str(Path.cwd() / "tools/compat/bcl_audit"))
import mixed_counts as mixed
import report
from frozen import reviewed_snapshot
from linked_events import LinkedFrame, parse_events, require
from mixed_returns import BITCAST, CORE_SHA, DEFINITIONS, ROOTS, SITES, check_graph


# In the reviewed Priority.dll, DoubleNext and SingleNext pass (-0, +0).
# The other Min/Max calls compare opposite nonzero values, or a converted
# input against 17 or -19. Only the two ties call IsNegative at IL_0017.
TIES = {("06000701", "IL_0078"), ("06000706", "IL_005C")}
# Same native ids as migrated overloads, distinct signed or UInt32 owners.
KEEP = {"0A00071F": 55, "0A000720": 45, "0A0037D7": 5}
WRONG_TARGET = {"0A00071F": "06000D52", "0A000720": "06000D50", "0A0037D7": "0600063A"}


def tree(row, branch):
    if row[6] == BITCAST:
        yield row + ("service",)
        return
    yield row + ("enter",)
    for (caller, pos), (_, operand, _, target) in SITES.items():
        if caller == row[6] and (pos not in (5, 23) or pos == branch):
            child = (row[0], CORE_SHA, caller, f"IL_{pos:04X}", operand, CORE_SHA,
                     target, "::".join(DEFINITIONS[target][:2]))
            yield from tree(child, branch)
    yield row + ("return",)


def check_pair(old, new, call, target):
    if not target:
        require(old == new, "unrelated dispatch changed")
        return
    _, site, _, _, entry, caller = call
    expected = ("::".join(DEFINITIONS[target][:2]), site, "20000", target, entry, caller)
    require(new == ("\t".join(expected) + "\n").encode(), "wrong migrated dispatch")


def reject(check, *args):
    try:
        check(*args)
    except ValueError:
        return
    raise AssertionError("accepted a changed " + check.__name__)


def prior_root(frames, priority):
    # Legacy nested returns precede their Priority parent in the old stream.
    for item in frames:
        if isinstance(item, LinkedFrame):
            yield from (event.row + (event.event,) for event in item.events())
            return
        yield item
        if item[1] == priority:
            return
    raise ValueError("missing previous root")


def predict(old, new):
    bindings, _ = mixed.bindings_for(mixed.declarations(5, None))
    visits, calls = mixed.direct_visits(old, bindings)
    targets = {key: token for key, (token, _, _) in calls.items() if token in ROOTS}
    previous = parse_events(read(old))
    expected, negatives = [], set()
    changed, kept = Counter(), Counter()
    priority = report.digest(old / "Priority.dll")
    pending = None
    with (old / "audit.tsv").open("rb") as before, (new / "audit.tsv").open("rb") as after:
        for number, (x, y) in enumerate(zip_longest(before, after), 1):
            if not x or not y:
                raise ValueError(f"dispatch length mismatch at row {number}")
            if pending is not None:
                token = targets.get(pending)
                check_pair(x, y, pending, token)
                _, site, _, raw, entry, method = pending
                # Real ablations. Restore one retired native pair per declaration
                # and remove one still-required pair per shared native id.
                if (token or raw) not in negatives:
                    # For aliases, substitute an actual dispatch from the migrated
                    # overload while retaining the untouched call-site identity.
                    fake = x
                    if not token:
                        target = WRONG_TARGET[raw]
                        name = "::".join(DEFINITIONS[target][:2])
                        fake = f"{name}\t{site}\t20000\t{target}\t{entry}\t{method}\n".encode()
                    reject(check_pair, x, fake, pending, token)
                    negatives.add(token or raw)
                if token:
                    changed[pending] += 1
                    root = (entry, priority, method, site, raw, CORE_SHA, token, "::".join(DEFINITIONS[token][:2]))
                    expected.extend(tree(root, 23 if (method, site) in TIES else 5))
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
                expected.extend(prior_root(previous, priority))
    require(not pending and next(previous, None) is None, "unconsumed prior calls")
    require(changed == {key: visits[key] for key in targets} and kept == KEEP and
            negatives == ROOTS | KEEP.keys(), "wrong migration or alias inventory")
    print("PASS", number, "dispatches,", changed.total(), "replacements,", kept.total(), "retained aliases")
    return expected


def read(folder):
    return [tuple(line.split("\t")) for line in (folder / "managed.tsv").read_text(encoding="utf-8").splitlines()]


def compare(expected, actual):
    for i, (want, got) in enumerate(zip_longest(expected, actual), 1):
        if want != got:
            raise ValueError(f"wrong managed row {i}, expected {want}, saw {got}")


def controls(expected, actual):
    # All replacements must still parse. Only the independent path comparison
    # may reject them, before the final frozen-file check.
    def replace(i, size, substitute):
        candidate = actual[:i] + substitute + actual[i + size:]
        list(parse_events(candidate))
        reject(compare, expected, candidate)

    def locate(caller, token, entry=None):
        return next(i for i, r in enumerate(actual) if r[2] == caller and r[6] == token
                    and r[-1] in ("enter", "service") and (not entry or r[0] == entry))

    i = locate("06001100", "0600120D")
    j = next(n for n, r in enumerate(actual) if r[1:] == actual[i][1:] and r[0] != actual[i][0])
    replace(i, 2, [])
    replace(i, 0, actual[i:i+2])
    replace(i, 2, actual[j:j+2])
    replace(i, j+2-i, actual[j:j+2] + actual[i+2:j] + actual[i:i+2])
    p = locate("06000673", "0600120D", "Decimal20Cases::DoubleMagnitude")
    replace(p, 2, [actual[p][:-1] + ("service",)])
    t = locate("06000673", "0600120F", "Decimal20Cases::DoubleNext")
    replace(t, 5, [(actual[t][0], *r[1:]) for r in actual[p:p+2]])
    s = locate("06000D49", BITCAST)
    replace(s, 1, [(*actual[s][:4], "2B000239", *actual[s][5:])])
    replace(s, 1, [(*actual[s][:-1], event) for event in ("enter", "return")])
    b = locate("060006F3", "0600063A")
    replace(b, 2, [(*r[:6], "060027DE", "System.UInt32::BigMul", r[-1]) for r in actual[b:b+2]])


def verify(previous, capture, output):
    require(report.check_capture(previous) == 5, "expected bcl-scale as previous input")
    old, new = previous / "priority", capture / "priority"
    for name in ("Priority.dll", "cases.tsv", "trace.tsv", "audit.log"):
        require(report.digest(old / name) == report.digest(new / name), "changed " + name)
    archive = report.baseline.read_json(report.ARCHIVE / "priority-summary.json")
    results = [f"PASS {name} 5" for name in archive["entries"]]
    results.append("NovaCLR priority methods=7114 rows=35570 exceptions=0")
    require((new / "audit.log").read_text(encoding="utf-8").splitlines() == results, "incomplete audit run")
    check_graph(report.Graph(previous / "scan.jsonl"), CORE_SHA)
    expected, actual = predict(old, new), read(new)
    compare(expected, actual)
    controls(expected, actual)
    require(report.check_capture(capture) == 6, "expected bcl-mixed capture")
    folder, summary = reviewed_snapshot(output / "ledger.csv")
    require(folder.name == "bcl-mixed" and (output / "summary.json").read_bytes() ==
            (folder / "summary.json").read_bytes(), "wrong report")
    for name, sha in summary["hashes"].items():
        require(report.digest(output / name) == sha, "report drift " + name)
    print("PASS", len(actual), "managed rows, 17 native reversions, 3 alias removals and 9 managed controls")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("previous", "capture", "report"):
        parser.add_argument("--" + option, required=True, type=Path)
    args = parser.parse_args()
    try:
        verify(args.previous, args.capture, args.report)
    except (ValueError, OSError, KeyError) as error:
        sys.exit(f"REJECT {error}")
