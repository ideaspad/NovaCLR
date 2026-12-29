"""TASK-032. Trace StringBuilder chunk reads, copies and immutable slices.

Use --hosts DIR --runtime FX --out NEW. Optional --baseline-hosts DIR
checks the preceding character-append build. Only NovaCLR sees mutations.
"""

import argparse
from collections import Counter
from pathlib import Path
import sys

from builder_append import require, table
from builder_append_slice import check_entries, prepare_fixture, run_hosts


HERE = Path(__file__).resolve().parent
NAMES = ["Snapshot", "Array", "Window", "Empty", "Invalid", "Recover", "Bounds"]
TEXT, ARRAY, SPAN = "060047E3", "060047F4", "060047F5"
MEMBERS = {TEXT: "0A000009", ARRAY: "0A000013", SPAN: "0A000016"}
# Caller, instruction offset, target, normal returns, unwinds.
SITES = [
    ("Snapshot", "0041", TEXT, 5, 0), ("Array", "0049", ARRAY, 5, 0), ("Window", "005D", SPAN, 5, 0),
    ("Empty", "002D", ARRAY, 5, 0), ("Empty", "003E", SPAN, 5, 0),
    ("Empty", "0046", TEXT, 5, 0), ("Empty", "0059", TEXT, 5, 0),
    ("Invalid", "0025", TEXT, 0, 2), ("Invalid", "0034", TEXT, 0, 1),
    ("Invalid", "0043", TEXT, 0, 1), ("Invalid", "004E", TEXT, 0, 1), ("Invalid", "00A4", TEXT, 5, 0),
    ("Recover", "003B", ARRAY, 0, 2), ("Recover", "004A", ARRAY, 0, 1),
    ("Recover", "005E", SPAN, 0, 1), ("Recover", "0070", SPAN, 0, 1), ("Recover", "00E9", ARRAY, 5, 0),
    ("Bounds", "004C", SPAN, 0, 2), ("Bounds", "005F", ARRAY, 0, 1),
    ("Bounds", "0073", SPAN, 0, 2), ("Bounds", "00B2", SPAN, 5, 0),
]


def check_trace(dispatch, managed, caller, core):
    methods = {TEXT: "ToString", ARRAY: "CopyTo", SPAN: "CopyTo"}
    hits = check_entries(dispatch, managed, caller, core, NAMES, MEMBERS, SITES, methods=methods)
    for edge, count in {
        (TEXT, "IL_0049", "06000966", "06000966", "enter"): 20,
        ("06000966", "IL_0000", "2B0001BE", "06008170", "enter"): 20,
        ("06000966", "IL_000E", "06000965", "06000965", "service"): 20,
        (TEXT, "IL_0068", SPAN, SPAN, "enter"): 20,
        (ARRAY, "IL_0006", "06000C99", "06000C99", "enter"): 19,
        (ARRAY, "IL_003D", SPAN, SPAN, "enter"): 15,
        (SPAN, "IL_0006", "2B000032", "06000CB1", "enter"): 56,
        (SPAN, "IL_000D", "060047E5", "060047E5", "enter"): 54,
        (SPAN, "IL_0058", "06000675", "06000675", "enter"): 127,
        (SPAN, "IL_008A", "0A00044A", "06001CD5", "enter"): 127,
        (SPAN, "IL_0096", "0A000139", "06001E8B", "enter"): 127,
        (SPAN, "IL_009B", "0A000203", "06001CE5", "enter"): 127,
        (SPAN, "IL_009B", "0A000203", "06001CE5", "unwind"): 1,
    }.items():
        require(hits[edge] == count, f"wrong chunk edge {edge} {hits[edge]} != {count}")


def compare(hosts, out, caller, facade, core, label, refusal_case=None):
    oracle = out / "oracle.tsv"
    if refusal_case:
        row = table(oracle)[NAMES.index(refusal_case)]
        oracle = out / f"{label}.tsv"
        oracle.write_text("\t".join(row) + "\n", encoding="ascii")
    status, stdout, stderr, dispatch, managed = run_hosts(hosts, out, caller, facade, core, label, oracle)
    if refusal_case:
        require(status == 1 and stderr.count(b"actual=-2147483648 status=5") == 5 and
                not dispatch.stat().st_size and not managed.stat().st_size, f"{label} expected preflight refusal")
    elif label == "baseline":
        errors = Counter(line.split()[0] for line in stderr.splitlines() if line.startswith(b"Entry::"))
        expected = {b"Entry::Invalid": 5, b"Entry::Recover": 5, b"Entry::Bounds": 5}
        require(status == 1 and errors == expected and
                not any(r[6] in MEMBERS for r in table(managed)),
                "baseline drift")
    else:
        require(not status and not stderr and b"methods=7 rows=35 exceptions=0" in stdout, "builder read differential")
        check_trace(dispatch, managed, caller, core)
    result = "5 refused" if refusal_case else "15 known mismatches" if status else "35 matched"
    print(f"{label} {result} per host", flush=True)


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
    caller, rows = prepare_fixture(out, core, HERE / "BuilderRead.cs.in", "ChunkRead", NAMES,
                                   ("System.Memory",))
    require(rows[5][2:] == ["406", "424", "347", "347", "351"], "destination recovery")
    if options.baseline_hosts:
        compare(options.baseline_hosts.resolve(), out, caller, facade, core, "baseline")
    hosts = options.hosts.resolve()
    compare(hosts, out, caller, facade, core, "linked")
    original = core.read_bytes()
    for label, case, blob, before, after in (
        ("previous", "Window", "067B9F1000040A051630992A", "9F100004", "A2100004"),
        ("slice", "Array", "03E028B304002B027B5009000A0359736407000A2A", "6407000A", "3301000A"),
        ("allocation", "Snapshot", "28BE01002B0A1200286E8100060228650900062A", "BE01002B", "0600002B"),
    ):
        code = bytes.fromhex(blob)
        require(original.count(code) == 1 and before in blob, f"{label} mutation drift")
        altered = out / label / core.name
        altered.parent.mkdir()
        altered.write_bytes(original.replace(code, bytes.fromhex(blob.replace(before, after, 1))))
        compare(hosts, out, caller, facade, altered, label, case)


if __name__ == "__main__":
    main()
