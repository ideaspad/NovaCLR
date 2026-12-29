"""TASK-032. Verify chunk cursor traversal and original CoreLib method edges.

Run with --hosts DIR --runtime FX --out NEW. Optional --baseline-hosts
accepts the preceding cursor projection. Only NovaCLR sees modified inputs.
"""

import argparse
from collections import Counter
from pathlib import Path
import sys

from builder_append import digest, require, table
from builder_append_slice import prepare_fixture, run_hosts


HERE = Path(__file__).resolve().parent
GET, COPY, NEXT, CURRENT = "060047E9", "06004857", "06004858", "06004859"
ROOTS = {
    GET: ("0A000007", "System.Text.StringBuilder::GetChunks"),
    COPY: ("0A000010", "System.Text.StringBuilder+ChunkEnumerator::GetEnumerator"),
    NEXT: ("0A000008", "System.Text.StringBuilder+ChunkEnumerator::MoveNext"),
    CURRENT: ("0A000009", "System.Text.StringBuilder+ChunkEnumerator::get_Current"),
}
# Per input: GetChunks, GetEnumerator, MoveNext, Current, Current unwinds,
# ManyChunkInfo constructors and shared-index moves.
COUNTS = {
    "Empty": (1, 0, 3, 2, 0, 0, 0),
    "SmallCopy": (1, 1, 7, 6, 0, 0, 0),
    "ManyCopy": (1, 0, 14, 12, 0, 1, 12),
    "BeforeStart": (1, 0, 1, 2, 1, 0, 0),
    "Default": (0, 0, 1, 1, 1, 0, 0),
    "Borrow": (1, 1, 9, 8, 0, 0, 0),
    "LiveView": (1, 0, 3, 2, 0, 0, 0),
    "Nine": (2, 1, 3, 3, 0, 2, 3),
    "Recovery": (1, 0, 1, 2, 1, 0, 0),
}
NAMES = list(COUNTS)


def check_trace(dispatch, managed, caller, core):
    rows, calls = table(managed), table(dispatch)
    source, target = digest(caller), digest(core)
    require(all(len(r) == 9 for r in rows) and all(len(r) == 6 for r in calls), "trace shape")
    entries, exits, hits = Counter(), Counter(), Counter()
    stack = []
    for row in rows:
        case, image, parent, il, operand, dest, token, method, event = row
        if not stack and token not in ROOTS:
            continue
        require(dest == target, "wrong cursor implementation")
        if token in ROOTS:
            member, expected = ROOTS[token]
            rid = NAMES.index(case.removeprefix("Entry::")) + 1
            require(image == source and parent == f"06{rid:06X}" and
                    member == operand and method == expected, "incorrect direct cursor edge")
            if event == "enter":
                require(not stack, "nested cursor entry")
                entries[(case, il, member, parent)] += 1
            else:
                status = "20001" if event == "unwind" else "20000"
                exits[(method, il, status, token, case, parent)] += 1
        if event in ("enter", "service", "throw"):
            if stack:
                require(image == target and parent == stack[-1][6] and case == stack[-1][0], "broken parent")
            if event == "enter":
                stack.append(row[:-1])
        else:
            require(event in ("return", "unwind") and stack and stack.pop() == row[:-1], "wrong cursor exit")
        hits[(parent, il, operand, token, event)] += 1
    require(not stack, "unterminated cursor call")
    members = {v[0] for v in ROOTS.values()}
    direct = Counter((row[0], row[1], row[3], row[5]) for row in calls
                     if row[2] in ("28", "6F") and row[3] in members)
    require(entries == direct, "missing cursor entry")
    require(Counter(tuple(row) for row in calls if row[2].startswith("2") and row[3] in ROOTS) == exits,
            "missing cursor exit")
    sites = {(case, il) for case, il, _, _ in entries}
    require(not any(row[2].startswith("1") and tuple(row[:2]) in sites for row in calls), "native cursor operation")
    events = Counter((row[0], row[6], row[8]) for row in rows)
    for case, counts in COUNTS.items():
        kinds = [(tok, "enter") for tok in ROOTS] + [(CURRENT, "unwind"), ("0600485D", "enter"),
                                                       ("0600485C", "enter")]
        for (token, event), expected in zip(kinds, counts, strict=True):
            actual = events[("Entry::" + case, token, event)]
            require(actual == 5 * expected, f"wrong {case} {token} {event} count {actual}")
    for edge, count in {
        (GET, "IL_0001", "0600485A", "0600485A", "enter"): 45,
        ("0600485A", "IL_0016", "0600485B", "0600485B", "enter"): 45,
        ("0600485A", "IL_0023", "0600485D", "0600485D", "enter"): 15,
        (NEXT, "IL_0024", "0600485C", "0600485C", "enter"): 75,
        (CURRENT, "IL_0024", "0A0014E9", "06001CC1", "enter"): 175,
        (CURRENT, "IL_0008", "06002496", "06002496", "unwind"): 15,
        ("06002496", "IL_0000", "06002242", "06002242", "enter"): 15,
        ("06002242", "IL_0005", "06001F56", "06001F56", "service"): 15,
        ("06002496", "IL_0005", "060018C5", "060018C5", "enter"): 15,
        ("060018C5", "IL_000B", "0600243E", "0600243E", "enter"): 15,
        ("0600243E", "IL_0002", "060005AB", "060005AB", "enter"): 15,
        ("060005AB", "IL_0001", "060005AA", "060005AA", "enter"): 15,
        ("060018C5", "IL_0016", "060005BC", "060005BC", "enter"): 15,
        ("06002496", "IL_000A", "00000000", "06002496", "throw"): 15,
    }.items():
        require(hits[edge] == count, f"wrong cursor edge {edge} {hits[edge]} != {count}")


def compare(hosts, out, caller, facade, core, label):
    status, stdout, stderr, dispatch, managed = run_hosts(hosts, out, caller, facade, core, label, out / "oracle.tsv")
    if label == "baseline":
        errors = Counter(line.split()[0] for line in stderr.splitlines() if line.startswith(b"Entry::"))
        expected = {("Entry::" + name).encode(): 5 for name in
                    ("ManyCopy", "BeforeStart", "Default", "LiveView", "Nine", "Recovery")}
        require(status == 1 and errors == expected and not any(row[6] in ROOTS for row in table(managed)),
                "baseline drift")
        print("baseline 30 known mismatches per host", flush=True)
    else:
        require(not status and not stderr and b"methods=9 rows=45 exceptions=0" in stdout, "cursor differential")
        check_trace(dispatch, managed, caller, core)
        print("linked 45 matched per host", flush=True)


def refusals(hosts, out, caller, facade, core):
    original = core.read_bytes()
    # Even an empty builder must reject malformed dependencies in unvisited
    # arms of the verified graph, including the many-chunk path.
    oracle = out / "empty.tsv"
    oracle.write_text("\t".join(table(out / "oracle.tsv")[0]) + "\n", encoding="ascii")
    for label, blob, before, after in (
        ("element", "02048DCA0400027DA61000042B11", "CA040002", "CB040002"),
        ("address", "027CA41000046F5C4800062A", "A4100004", "A3100004"),
        ("memory", "7BA010000473E914000A2A", "E914000A", "4A04000A"),
        ("exception", "2E284222000673C51800067A2E285B220006", "C5180006", "870C0006"),
    ):
        code = bytes.fromhex(blob)
        require(original.count(code) == 1 and blob.count(before) == 1, f"{label} mutation drift")
        altered = out / label / core.name
        altered.parent.mkdir()
        altered.write_bytes(original.replace(code, bytes.fromhex(blob.replace(before, after, 1))))
        status, _, stderr, dispatch, managed = run_hosts(hosts, out, caller, facade, altered, label, oracle)
        require(status == 1 and stderr.count(b"actual=-2147483648 status=5") == 5 and
                not dispatch.stat().st_size and not managed.stat().st_size, f"{label} preflight refusal")
        print(f"{label} 5 refused per host", flush=True)


def main():
    parser = argparse.ArgumentParser()
    for name in ("hosts", "runtime", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=HERE.parents[2])
    parser.add_argument("--baseline-hosts", type=Path)
    options = parser.parse_args()
    sys.path.insert(0, str(options.source.resolve() / "tests/compat/bcl_audit"))
    from scalar_cases import framework

    facade, core = framework(options.runtime.resolve())
    out = options.out.resolve()
    caller, rows = prepare_fixture(out, core, HERE / "BuilderChunks.cs.in", "Cursors", NAMES, ("System.Memory",))
    require(rows[0][2:] == ["0", "1", "7", "0", "7"], "empty reference")
    if options.baseline_hosts:
        compare(options.baseline_hosts.resolve(), out, caller, facade, core, "baseline")
    hosts = options.hosts.resolve()
    compare(hosts, out, caller, facade, core, "linked")
    refusals(hosts, out, caller, facade, core)


if __name__ == "__main__":
    main()
