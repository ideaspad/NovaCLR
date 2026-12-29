"""TASK-032. Verify shared character memory and original CoreLib method edges.

Run with --hosts DIR --runtime FX --out NEW. Optional --baseline-hosts
accepts the prior memory projection. Only NovaCLR sees modified inputs.
"""

import argparse
from collections import Counter
from pathlib import Path
import sys

from builder_append import digest, require, table
from builder_append_slice import prepare_fixture, run_hosts


HERE = Path(__file__).resolve().parent
LENGTH, TAIL, SLICE, SPAN = "06001CC6", "06001CC9", "06001CCA", "06001CCB"
READ_TAIL, READ_SLICE = "06001CE9", "06001CEA"
ROOTS = {
    LENGTH: ("0A000017", "System.ReadOnlyMemory`1::get_Length"),
    TAIL: ("0A00000C", "System.ReadOnlyMemory`1::Slice"),
    SLICE: ("0A00000B", "System.ReadOnlyMemory`1::Slice"),
    SPAN: ("0A00000D", "System.ReadOnlyMemory`1::get_Span"),
    READ_TAIL: ("0A00001F", "System.ReadOnlySpan`1::Slice"),
    READ_SLICE: ("0A00000E", "System.ReadOnlySpan`1::Slice"),
}
# Calls per input in root order, followed by named and unnamed range throws.
COUNTS = {
    "Aliases": (0, 1, 1, 4, 0, 1, 0, 0),
    "Growth": (0, 0, 1, 3, 0, 0, 0, 0),
    "Default": (0, 1, 1, 1, 0, 0, 0, 0),
    "Many": (20, 0, 10, 20, 0, 0, 0, 0),
    "Array": (0, 2, 1, 3, 0, 0, 0, 0),
    "Text": (0, 1, 1, 2, 0, 0, 0, 0),
    "Invalid": (0, 1, 2, 1, 0, 0, 2, 0),
    "Replace": (0, 0, 1, 3, 0, 0, 0, 0),
    "SpanTail": (0, 1, 0, 1, 3, 2, 0, 2),
    "Separate": (0, 0, 2, 3, 0, 0, 0, 0),
    "EmptyBlock": (0, 0, 2, 1, 1, 0, 1, 0),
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
        require(dest == target, "wrong character view implementation")
        if token in ROOTS:
            member, expected = ROOTS[token]
            rid = NAMES.index(case.removeprefix("Entry::")) + 1
            require(image == source and parent == f"06{rid:06X}" and
                    member == operand and method == expected, "incorrect direct character view edge")
            if event == "enter":
                require(not stack, "nested character view entry")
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
            require(event in ("return", "unwind") and stack and stack.pop() == row[:-1], "wrong character view exit")
        hits[(parent, il, operand, token, event)] += 1
    require(not stack, "unterminated character view call")
    members = {v[0] for v in ROOTS.values()}
    direct = Counter((row[0], row[1], row[3], row[5]) for row in calls
                     if row[2] in ("28", "6F") and row[3] in members)
    require(entries == direct, "missing character view entry")
    require(Counter(tuple(row) for row in calls if row[2].startswith("2") and row[3] in ROOTS) == exits,
            "missing character view exit")
    sites = {(case, il) for case, il, _, _ in entries}
    require(not any(row[2].startswith("1") and tuple(row[:2]) in sites for row in calls), "native character view operation")
    events = Counter((row[0], row[6], row[8]) for row in rows)
    for case, counts in COUNTS.items():
        kinds = [(tok, "enter") for tok in ROOTS] + [("06002475", "throw"), ("0600244A", "throw")]
        for (token, event), expected in zip(kinds, counts, strict=True):
            actual = events[("Entry::" + case, token, event)]
            require(actual == 5 * expected, f"wrong {case} {token} {event} count {actual}")
    for edge, count in {
        (SPAN, "IL_0000", "2B000328", "06008382", "service"): 210,
        (SPAN, "IL_001A", "06000A81", "06000A81", "enter"): 205,
        (SPAN, "IL_0029", "06000B35", "06000B35", "enter"): 205,
        (SPAN, "IL_0031", "060006EB", "060006EB", "enter"): 205,
        ("060006EB", "IL_0001", "0600811B", "0600811B", "service"): 205,
        ("060006EB", "IL_0006", "060006FC", "060006FC", "enter"): 205,
        ("060006FC", "IL_0006", "06008166", "06008166", "enter"): 205,
        ("060006EB", "IL_000C", "060005E0", "060005E0", "enter"): 205,
        (SPAN, "IL_0040", "06000B35", "06000B35", "enter"): 205,
        (SPAN, "IL_004D", "060009BF", "060009BF", "enter"): 10,
        (SPAN, "IL_005E", "060009E2", "060009E2", "enter"): 10,
        (SPAN, "IL_0067", "06008119", "06008119", "enter"): 195,
        ("06008119", "IL_0006", "06008142", "06008142", "enter"): 195,
        (SPAN, "IL_0074", "2B00032C", "06007BA9", "service"): 195,
        (SPAN, "IL_00C9", "2B00032F", "06008366", "service"): 205,
        (SPAN, "IL_00D4", "0A000819", "06001CD8", "enter"): 210,
        (TAIL, "IL_0026", "0A00075F", "06001CC2", "enter"): 30,
        (SLICE, "IL_0024", "0A00075F", "06001CC2", "enter"): 100,
        (READ_TAIL, "IL_0023", "0A000819", "06001CD8", "enter"): 15,
        (READ_SLICE, "IL_0021", "0A000819", "06001CD8", "enter"): 10,
        (TAIL, "IL_000B", "06002475", "06002475", "unwind"): 5,
        (SLICE, "IL_0010", "06002475", "06002475", "unwind"): 10,
        ("06002475", "IL_0001", "060024BD", "060024BD", "enter"): 15,
        ("06002475", "IL_0006", "06000C9F", "06000C9F", "enter"): 15,
        ("06000C9F", "IL_0007", "06000C8A", "06000C8A", "enter"): 15,
        ("06000C9F", "IL_0012", "060005BC", "060005BC", "enter"): 15,
        ("06002475", "IL_000B", "00000000", "06002475", "throw"): 15,
    }.items():
        require(hits[edge] == count, f"wrong character view edge {edge} {hits[edge]} != {count}")


def compare(hosts, out, caller, facade, core, label):
    status, stdout, stderr, dispatch, managed = run_hosts(hosts, out, caller, facade, core, label, out / "oracle.tsv")
    if label == "baseline":
        errors = Counter(line.split()[0] for line in stderr.splitlines() if line.startswith(b"Entry::"))
        expected = {("Entry::" + name).encode(): 5 for name in
                    ("Growth", "Invalid", "Replace", "Separate", "EmptyBlock")}
        require(status == 1 and errors == expected and not any(
                row[6] in (TAIL, SLICE, SPAN, LENGTH) for row in table(managed)),
                "baseline drift")
        print("baseline 25 known mismatches per host", flush=True)
    else:
        require(not status and not stderr and b"methods=11 rows=55 exceptions=0" in stdout, "character view differential")
        check_trace(dispatch, managed, caller, core)
        print("linked 55 matched per host", flush=True)


def refusals(hosts, out, caller, facade, core):
    original = core.read_bytes()
    # The first case uses only arrays. Unvisited manager and exception
    # dependencies must still be checked before any user code is run.
    oracle = out / "aliases.tsv"
    oracle.write_text("\t".join(table(out / "oracle.tsv")[0]) + "\n", encoding="ascii")
    for label, blob, before, after in (
        ("element", "027B1308000A0C0839BD000000D00400001B28810A0006D0", "0400001B", "4F02001B"),
        ("manager", "08282D03002B6F6207000A13051105282E03002B0A1205286307000A0B027B1408000A",
         "6207000A", "6307000A"),
        ("type", "027B0B1600042866810006", "0B160004", "07160004"),
        ("address", "4A2400060609282F03002B0A11040B0607731908000A2A", "2F03002B", "B304002B"),
        ("slice", "027B1408000A035804735F07000A2A", "5F07000A", "1908000A"),
        ("parameter", "0228BD240006739F0C00067A", "BD240006", "42220006"),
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
    caller, rows = prepare_fixture(out, core, HERE / "BuilderViews.cs.in", "Views", NAMES, ("System.Memory",))
    require(rows[-1][2:] == ["5", "6", "12", "5", "12"], "empty block reference")
    if options.baseline_hosts:
        compare(options.baseline_hosts.resolve(), out, caller, facade, core, "baseline")
    hosts = options.hosts.resolve()
    compare(hosts, out, caller, facade, core, "linked")
    refusals(hosts, out, caller, facade, core)


if __name__ == "__main__":
    main()
