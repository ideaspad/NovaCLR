"""Compare original StringBuilder.Append(Char[] / ReadOnlySpan<Char>) frames.

Use --hosts DIR --runtime FX --out NEW. The optional --baseline-hosts DIR
pins the preceding string-slice host. Modified images only enter NovaCLR.
"""

import argparse
from collections import Counter
from pathlib import Path
import sys

from builder_append import require, table
from builder_append_slice import check_entries, prepare_fixture, run_hosts


HERE = Path(__file__).resolve().parent
NAMES = ["Borrow", "Window", "Arrays", "Empty", "Invalid", "Full"]
PART, ARRAY, SPAN = "060047EC", "06004809", "0600480A"
MEMBERS = {PART: "0A000017", ARRAY: "0A000018", SPAN: "0A00000A"}
# Caller, instruction offset, target, normal returns, unwinds.
SITES = [
    ("Borrow", "0026", SPAN, 5, 0), ("Borrow", "003A", SPAN, 5, 0),
    ("Window", "0023", SPAN, 5, 0), ("Window", "0033", SPAN, 5, 0), ("Window", "003B", SPAN, 5, 0),
    ("Arrays", "001B", PART, 5, 0), ("Arrays", "0027", ARRAY, 5, 0), ("Arrays", "0031", PART, 5, 0),
    ("Empty", "0011", SPAN, 5, 0), ("Empty", "0017", ARRAY, 5, 0), ("Empty", "0020", PART, 5, 0),
    ("Empty", "002D", ARRAY, 5, 0), ("Empty", "003C", PART, 5, 0), ("Empty", "0051", SPAN, 5, 0),
    ("Invalid", "001A", PART, 0, 2), ("Invalid", "002D", PART, 0, 1),
    ("Invalid", "0039", PART, 0, 2), ("Invalid", "008D", PART, 5, 0),
    ("Full", "0017", PART, 5, 0), ("Full", "0021", PART, 0, 5),
    ("Full", "004F", SPAN, 0, 5), ("Full", "008A", PART, 5, 0),
]


def check_trace(dispatch, managed, caller, core):
    hits = check_entries(dispatch, managed, caller, core, NAMES, MEMBERS, SITES)
    for edge, count in {
        (SPAN, "IL_0002", "2B000006", "06007BAF", "enter"): 40,
        (SPAN, "IL_0009", "0A000011", "06001CDA", "enter"): 40,
        (SPAN, "IL_000E", "06004848", "06004848", "enter"): 40,
        (ARRAY, "IL_0005", "2B0001C3", "06007BA9", "service"): 10,
        (ARRAY, "IL_000D", "06004848", "06004848", "enter"): 10,
        (PART, "IL_0006", "2B000032", "06000CB1", "enter"): 45,
        (PART, "IL_0011", "2B000032", "06000CB1", "enter"): 43,
        (PART, "IL_0026", "06000C9D", "06000C9D", "unwind"): 5,
        (PART, "IL_0042", "00000000", PART, "throw"): 2,
        (PART, "IL_004F", "06004848", "06004848", "enter"): 25,
        ("06004848", "IL_005A", "06004849", "06004849", "enter"): 40,
        ("06004849", "IL_006E", "06004851", "06004851", "enter"): 35,
        ("06004849", "IL_003C", "0A0001F5", "06001CD8", "enter"): 20,
        ("06004849", "IL_007B", "0A0001F5", "06001CD8", "enter"): 35,
    }.items():
        require(hits[edge] == count, f"wrong character edge {edge} {hits[edge]} != {count}")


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
        require(status == 1 and errors == {b"Entry::Invalid": 5, b"Entry::Full": 5} and
                stderr.count(b"actual=-1 status=0") == 10 and not any(r[6] in MEMBERS for r in table(managed)),
                "baseline drift")
    else:
        require(not status and not stderr and b"methods=6 rows=30 exceptions=0" in stdout, "append differential")
        check_trace(dispatch, managed, caller, core)
    result = "5 refused" if refusal_case else "10 known mismatches" if status else "30 matched"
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
    caller, rows = prepare_fixture(out, core, HERE / "BuilderAppendChars.cs.in", "CharAppend", NAMES,
                                   ("System.Memory",))
    require(rows[5][2:] == ["244", "245", "65779", "244", "65779"], "capacity recovery")
    if options.baseline_hosts:
        compare(options.baseline_hosts.resolve(), out, caller, facade, core, "baseline")
    hosts = options.hosts.resolve()
    compare(hosts, out, caller, facade, core, "linked")
    original = core.read_bytes()
    for label, case, blob, before, after in (
        ("span-field", "Borrow", "0F007B8807000A2A", "8807000A", "1E08000A"),
        ("array-element", "Arrays", "0203048F0B010002052848480006022A", "0B010002", "6E010002"),
    ):
        code = bytes.fromhex(blob)
        require(original.count(code) == 1 and before in blob, f"{label} mutation drift")
        altered = out / label / core.name
        altered.parent.mkdir()
        altered.write_bytes(original.replace(code, bytes.fromhex(blob.replace(before, after, 1))))
        compare(hosts, out, caller, facade, altered, label, case)


if __name__ == "__main__":
    main()
