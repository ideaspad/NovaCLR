"""TASK-032. Audit StringBuilder.ToString on an Object.ToString virtual slot.

Run with --hosts DIR --runtime FX --out NEW. --baseline-hosts DIR is
optional. Only NovaCLR sees the isolated dependency mutations.
"""

import argparse
from collections import Counter
from pathlib import Path
import sys

from builder_append import require, table
from builder_append_slice import check_entries, prepare_fixture, run_hosts


HERE = Path(__file__).resolve().parent
NAMES = ["Empty", "Chunks", "Deep", "SharedSlot", "Recover"]
SNAPSHOT = "060047E2"
OBJECT_SLOT = "0A000007"
SITES = [
    ("Empty", "0007", SNAPSHOT, 5, 0), ("Empty", "0017", SNAPSHOT, 5, 0),
    ("Empty", "0024", SNAPSHOT, 5, 0), ("Chunks", "003D", SNAPSHOT, 5, 0),
    ("Chunks", "0044", SNAPSHOT, 5, 0), ("Chunks", "0066", SNAPSHOT, 5, 0),
    ("Deep", "0034", SNAPSHOT, 5, 0), ("SharedSlot", "0013", SNAPSHOT, 5, 0),
    ("Recover", "0036", SNAPSHOT, 5, 0),
]


def check_trace(dispatch, managed, caller, core):
    hits = check_entries(dispatch, managed, caller, core, NAMES, {SNAPSHOT: OBJECT_SLOT},
                         SITES, methods={SNAPSHOT: "ToString"})
    for edge, count in {
        (SNAPSHOT, "IL_0001", "060047E5", "060047E5", "enter"): 45,
        (SNAPSHOT, "IL_000F", "060047E5", "060047E5", "enter"): 35,
        (SNAPSHOT, "IL_0015", "06000966", "06000966", "enter"): 35,
        ("06000966", "IL_0000", "2B0001BE", "06008170", "enter"): 35,
        ("06000966", "IL_000E", "06000965", "06000965", "service"): 35,
        (SNAPSHOT, "IL_0041", "060009E2", "060009E2", "enter"): 140,
        (SNAPSHOT, "IL_0060", "060009BF", "060009BF", "enter"): 140,
        (SNAPSHOT, "IL_0066", "2B0001C0", "06008363", "service"): 140,
        (SNAPSHOT, "IL_006C", "2B0001C3", "06007BA9", "service"): 140,
        (SNAPSHOT, "IL_0074", "2B0001C4", "0600036B", "enter"): 140,
    }.items():
        require(hits[edge] == count, f"wrong snapshot edge {edge} {hits[edge]} != {count}")
    moves = Counter(row[0] for row in table(managed)
                    if row[2] == SNAPSHOT and row[3] == "IL_0074" and row[8] == "return")
    require(moves == {"Entry::Empty": 5, "Entry::Chunks": 65, "Entry::Deep": 50,
                      "Entry::SharedSlot": 5, "Entry::Recover": 15}, "per-case chunk copies")
    # Same MemberRef, different receiver. Neither a String nor a null
    # reference may enter the StringBuilder override.
    for name, offset in (("SharedSlot", "IL_0019"), ("Recover", "IL_001E")):
        require(sum(row[:4] == ["Entry::" + name, offset, "6F", OBJECT_SLOT]
                    for row in table(dispatch)) == 5, "missing shared callvirt")


def compare(hosts, out, caller, facade, core, label):
    status, stdout, stderr, dispatch, managed = run_hosts(hosts, out, caller, facade, core, label, out / "oracle.tsv")
    require(not status and not stderr and b"methods=5 rows=25 exceptions=0" in stdout, "snapshot differential")
    if label == "baseline":
        require(not any(row[6] == SNAPSHOT for row in table(managed)), "baseline already linked")
        expected = {("Entry::" + name, "IL_" + offset): 5 for name, offset, *_ in SITES}
        actual = Counter(tuple(row[:2]) for row in table(dispatch)
                         if row[2].startswith("1") and tuple(row[:2]) in expected)
        require(actual == expected, "missing original baseline sites")
    else:
        check_trace(dispatch, managed, caller, core)
    print(f"{label} 25 matched per host", flush=True)


def refusals(hosts, out, caller, facade, core):
    original = core.read_bytes()
    cases = table(out / "oracle.tsv")
    for label, case, blob, before, after in (
        ("empty", "Deep", "2D067E810300042A0228E5470006", "81030004", "A0100004"),
        ("previous", "Chunks", "077B9F1000040B072D9A062A", "9F100004", "A2100004"),
        ("generic", "Empty", "0928C001002B0828C301002B", "C001002B", "B304002B"),
        ("offset", "SharedSlot", "6FBF0900060928C001002B", "060928", "061728"),
    ):
        code = bytes.fromhex(blob)
        require(original.count(code) == 1 and blob.count(before) == 1, f"{label} mutation drift")
        altered = out / label / core.name
        altered.parent.mkdir()
        altered.write_bytes(original.replace(code, bytes.fromhex(blob.replace(before, after, 1))))
        oracle = out / (label + ".tsv")
        oracle.write_text("\t".join(cases[NAMES.index(case)]) + "\n", encoding="ascii")
        status, _, stderr, dispatch, managed = run_hosts(hosts, out, caller, facade, altered, label, oracle)
        if label == "offset":
            # The single-chunk string leaves no room for a one-unit shift.
            # This remains verifiable IL. Refuse the actual out-of-range
            # write at execution without retrying the native formatter.
            require(status == 1 and stderr.count(b"actual=-2147483648 status=3") == 5 and
                    stderr.count(b"invalid builder interior reference") == 5, "unbounded interior reference")
            require(not any(row[0:2] == ["Entry::SharedSlot", "IL_0013"] and row[2].startswith("1")
                            for row in table(dispatch)), "fallback after failed borrow")
        else:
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
    caller, rows = prepare_fixture(out, core, HERE / "BuilderSnapshot.cs.in", "Snapshot", NAMES)
    require(rows[0][2:] == rows[3][2:] == ["0", "1", "65535", "0", "65535"], "identity drift")
    if options.baseline_hosts:
        compare(options.baseline_hosts.resolve(), out, caller, facade, core, "baseline")
    hosts = options.hosts.resolve()
    compare(hosts, out, caller, facade, core, "linked")
    refusals(hosts, out, caller, facade, core)


if __name__ == "__main__":
    main()
