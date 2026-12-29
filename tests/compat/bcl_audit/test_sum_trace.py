"""Task 054. Replay a pinned baseline and test a future portable Int32 Sum transition.

From checkout root, Python 3.11:
python -B tests/compat/bcl_audit/test_sum_trace.py --public PUBLIC --priority PRIORITY
PUBLIC contains sum_trace.py output under trace/. PRIORITY holds run_hosts output.
Use --baseline O for the post-BigMul pair. The default remains L.
Optional --candidate DIR checks the new portable public trace/{base,sweep} captures.
Exit zero means the route checks passed. Synthetic transitions are checker tests only.
This does not check SIMD parity, missing-dependency policy or the full nested IL graph.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path.cwd() / "tests/compat/bcl_audit"))
import priority_sum as audit
import sum_trace as probe
from linked_events import LinkedFrame, parse_events
from migration import require

LINQ = "1c6886fb239a6af59da0dc1561d9f010e2e983a1e826d6e8f8a61f7ea42a3af1"
TARGET = "0600010D"
NAME = "System.Linq.Enumerable::Sum"
PUBLIC = {
    "base": ("ab08e386de96d1403b5d1019552ff400539f4343898465584204f0f1fd67cc01",
             "d299c57d25580b8805eaad94f1c2f2222a5122ea8a3bf7c3d1d2f6a96a5afd71", 60),
    "sweep": ("607b4b1400431cfce8107c97140fa1e9de0bf5c52dec8feed5c07afdc566e565",
              "56fdf97c8c8ffe4fc0e4d541c29fc098b2b224d7a4fb81077e51474f95fa75e9", 660),
}
PARALLEL = ("System.Linq.Parallel, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a",
            "System.Linq.ParallelEnumerable",
            "cc=00 arity=0 required=1 (class [System.Linq.Parallel]System.Linq.ParallelQuery`1<Int32>)->Int32")


def rows(path):
    return [tuple(s.split("\t")) for s in path.read_text(encoding="utf8").splitlines()]


def reject(check, *args):
    try:
        check(*args)
    except ValueError:
        return
    raise AssertionError(f"{check.__name__} accepted invalid evidence")


def replacement(call, outcome):
    return (NAME, call[1], "20001" if outcome == "unwind" else "20000", TARGET, *call[4:])


def transition(before, after, managed, dll, expected, targets=None):
    """Compare ordered visits, keeping every original call and unrelated handler."""
    require(len(before) == len(after), "dispatch length mismatch")
    frames = iter(parse_events(managed))
    visits = 0
    for i, old in enumerate(before):
        if old[2:4] != probe.NATIVE["Sum"] or (targets is not None and before[i - 1] not in targets):
            require(old == after[i], f"unrelated dispatch drift at row {i + 1}")
            continue
        call = before[i - 1]
        outcome = expected[visits]
        require(after[i] == replacement(call, outcome), f"wrong route at {call}")
        edge = (call[4], dll, call[5], call[1], call[3], LINQ, TARGET, NAME)
        frame = next(frames, None)
        require(isinstance(frame, LinkedFrame) and frame.row == edge and frame.outcome == outcome,
                f"missing or mismatched managed root at {call}")
        visits += 1
    require(visits == len(expected) and next(frames, None) is None, "managed visit drift")


def exercise(before, dll, expected):
    after, events, indices = list(before), [], []
    for i, row in enumerate(before):
        if row[2:4] != probe.NATIVE["Sum"]:
            continue
        call = before[i - 1]
        outcome = expected[len(indices)]
        indices.append(i)
        after[i] = replacement(call, outcome)
        edge = (call[4], dll, call[5], call[1], call[3], LINQ, TARGET, NAME)
        events.append(edge + ("enter",))
        if outcome == "unwind":
            # Structural test only. This is not a claim about an actual throw site.
            events.append((call[4], LINQ, TARGET, "IL_0000", "00000000", LINQ, TARGET, NAME, "throw"))
        events.append(edge + (outcome,))
    transition(before, after, events, dll, expected)
    i = indices[0]
    for broken in (before, after[:i] + after[i + 1:], after[:i] + [after[indices[-1]]] + after[i + 1:]):
        reject(transition, before, broken, events, dll, expected)
    for broken in ([], events[1:], events[:-1], events + events[:2], events[:2] + events[:-2]):
        reject(transition, before, after, broken, dll, expected)
    for col in range(8):
        # Replace both sides of one balanced pair, retaining counts and nesting.
        wrong = [e[:col] + (events[-1][col] if col == 0 else "0" * len(e[col]),) + e[col + 1:]
                 for e in events[:2]]
        reject(transition, before, after, wrong + events[2:], dll, expected)


BASELINES = {
    "L": ("e67fb9d43b229d1f4b732230faa287efdafd16140d6af72e6c8637b0a620bb9b",
          audit.DISPATCH, audit.MANAGED),
    "O": ("b51d0cb39066cc067bc7b2866e33f03e717e244e728306062a18914747c63c25",
          "3eb0a60840387e6a698c722d52ebe3957f0a6585146bf7d28500c5f183951d8f",
          "8ec9e8adf3993c802bd3e504cee17f4eca133694c1eace9f05ee4e54b781816a"),
}


def public(root, candidate, baseline="L"):
    summary = root / "trace/trace.json"
    require(audit.digest(summary) == BASELINES[baseline][0], f"wrong {baseline} public capture")
    for case, (sites_sha, oracle_sha, count) in PUBLIC.items():
        folder = root / "trace" / case
        dll = json.loads(summary.read_text(encoding="utf8"))[case]["sha256"]["SumProbe.dll"]
        require(audit.digest(root / case / "caller/bin/Release/net10.0/SumProbe.dll") == dll and
                audit.digest(folder / "sites.out") == sites_sha and
                audit.digest(folder / "portable.out") == oracle_sha, "wrong probe inputs")
        values = {r[1]: list(map(int, r[2:])) for r in rows(folder / "portable.out")}
        methods = probe.sites(rows(folder / "sites.out"), list(values))
        for mode in ("default", "portable", "default.missing", "portable.missing"):
            require(probe.check_trace(folder, mode, methods, values) == count, "wrong native count")
        before = rows(folder / "portable.dispatch.tsv")
        expected = ["unwind" if v == probe.OVERFLOW else "return"
                    for name, data in values.items() if name not in probe.PROBES for v in data]
        exercise(before, dll, expected)
        if candidate:
            new = candidate / "trace" / case
            transition(before, rows(new / "portable.dispatch.tsv"), rows(new / "portable.managed.tsv"),
                       dll, expected)
        print(case, "native per mode", count, "synthetic transition and counterexamples OK")


def priority(folder, baseline="L"):
    summary = audit.report.baseline.read_json(audit.ARCHIVE / "priority-summary.json", audit.SUMMARY)
    path = audit.ARCHIVE / "priority-sites.csv"
    require(audit.digest(path) == summary["sites_sha256"], "wrong Priority sites")
    _, dispatch, managed = BASELINES[baseline]
    require(audit.digest(folder / "audit.tsv") == dispatch and
            audit.digest(folder / "managed.tsv") == managed, f"wrong {baseline} streams")
    stamps = {audit.priority.binding(asm, owner, "Sum", sig, ""): owner
              for asm, owner, sig in (audit.INT_SUM, PARALLEL)}
    selected = {tuple(r[k] for k in audit.priority.TRACE): stamps[r["binding"]]
                for r in audit.report.rows(path) if r["binding"] in stamps}
    require(Counter(selected.values()) == {audit.INT_SUM[1]: 18, PARALLEL[1]: 14}, "site drift")
    visits, pairs = Counter(), []
    with (folder / "audit.tsv").open(encoding="utf8") as stream:
        previous = None
        for line in stream:
            if "\t1002F\t00000006\t" in line:
                call = tuple(previous.rstrip().split("\t"))
                handler = tuple(line.rstrip().split("\t"))
                require(handler == (*call[:2], *probe.NATIVE["Sum"], *call[4:]), "crossed handler")
                visits[call] += 1
                pairs.extend((call, handler))
            previous = line
    require(len(visits) == 49 and visits.total() == 245 and all(visits[r] == 5 for r in selected),
            "shared handler drift")
    # Exercise the actual shared-handler subsequence. A synthetic all-return
    # sequence tests routing alone, without inferring Priority exception outcomes.
    targets = {call for call, owner in selected.items() if owner == audit.INT_SUM[1]}
    controls = {call for call, owner in selected.items() if owner == PARALLEL[1]}
    dll = summary["dll_sha256"]
    after, events = pairs.copy(), []
    expected = ["return"] * 90
    for i in range(0, len(pairs), 2):
        call = pairs[i]
        if call in targets:
            after[i + 1] = replacement(call, "return")
            edge = (call[4], dll, call[5], call[1], call[3], LINQ, TARGET, NAME)
            events.extend([edge + ("enter",), edge + ("return",)])
    transition(pairs, after, events, dll, expected, targets)
    # Revert one target and convert one parallel control. Both totals survive.
    target = next(i for i, row in enumerate(pairs) if row in targets)
    for i, row in enumerate(pairs):
        if row in controls:
            broken = after.copy()
            broken[target + 1] = pairs[target + 1]
            broken[i + 1] = replacement(row, "return")
            reject(transition, pairs, broken, events, dll, expected, targets)
    reject(transition, pairs, after[:-2], events, dll, expected, targets)
    print("Priority native Enumerable=90 ParallelEnumerable=70 other=85, 70 swapped routes rejected")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--public", type=Path, required=True)
    parser.add_argument("--priority", type=Path, required=True)
    parser.add_argument("--candidate", type=Path)
    parser.add_argument("--baseline", choices=BASELINES, default="L")
    options = parser.parse_args()
    public(options.public, options.candidate, options.baseline)
    priority(options.priority, options.baseline)

