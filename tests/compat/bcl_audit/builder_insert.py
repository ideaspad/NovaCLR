"""TASK-032/054. Differential and CoreLib IL trace checks for StringBuilder.Insert overloads.

Covers Insert(int, char), Insert(int, string), Insert(int, string, int),
Insert(int, char[]), Insert(int, char[], int, int), and Insert(int, ReadOnlySpan<char>).
Run with --hosts DIR --runtime FX --out NEW. Optional --baseline-hosts DIR
verifies pre-migration chunk/ParamName discrepancies.
"""

import argparse
from collections import Counter
from pathlib import Path
import subprocess
import sys


HERE = Path(__file__).resolve().parent
NAMES = ["CharInsert", "TextAndSpan", "SplitOverlap", "RepeatInsert", "BoundsError", "CapacityError", "Null"]
INS_CHAR, INS_STR, INS_REP = "06004821", "0600481C", "060047F6"
INS_ARR, INS_PART, INS_SPAN = "06004822", "06004823", "0600482D"
MEMBERS = {
    INS_CHAR: "0A000009", INS_STR: "0A000013", INS_PART: "0A000015",
    INS_ARR: "0A000016", INS_SPAN: "0A000019", INS_REP: "0A00001B",
}
METHODS = {tok: "Insert" for tok in MEMBERS}
SITES = [
    ("CharInsert", "0036", INS_CHAR, 5, 0), ("CharInsert", "0044", INS_CHAR, 5, 0),
    ("CharInsert", "0052", INS_CHAR, 5, 0),
    ("TextAndSpan", "0044", INS_STR, 5, 0), ("TextAndSpan", "006A", INS_PART, 1, 0),
    ("TextAndSpan", "0077", INS_PART, 4, 0), ("TextAndSpan", "0080", INS_ARR, 5, 0),
    ("TextAndSpan", "00A8", INS_SPAN, 5, 0),
    ("SplitOverlap", "0038", INS_STR, 5, 0),
    ("RepeatInsert", "0049", INS_REP, 5, 0),
    ("BoundsError", "0020", INS_CHAR, 0, 2), ("BoundsError", "006C", INS_CHAR, 2, 0),
    ("BoundsError", "00A1", INS_PART, 0, 1), ("BoundsError", "00D5", INS_CHAR, 1, 0),
    ("BoundsError", "0121", INS_PART, 0, 1), ("BoundsError", "0168", INS_CHAR, 1, 0),
    ("BoundsError", "019C", INS_REP, 0, 1), ("BoundsError", "01E4", INS_REP, 1, 0),
    ("CapacityError", "0020", INS_REP, 0, 2), ("CapacityError", "004A", INS_CHAR, 2, 0),
    ("CapacityError", "007B", INS_STR, 0, 3), ("CapacityError", "00B5", INS_CHAR, 3, 0),
    ("Null", "0015", INS_CHAR, 4, 0),
]


def run_deps(hosts, out, caller, deps, label, oracle, require):
    dispatch, managed = [out / f"{label}.{kind}.tsv" for kind in ("dispatch", "managed")]
    outcomes = []
    loads = [item for path in deps for item in ("--load", path)]
    for name in ("priority_plain", "bcl_audit_host"):
        extra = [dispatch, managed] if name == "bcl_audit_host" else []
        proc = subprocess.run([hosts / (name + ".exe"), *loads, caller, oracle, *extra],
                              cwd=out, capture_output=True, timeout=180)
        (out / f"{label}.{name}.log").write_bytes(proc.stdout + proc.stderr)
        outcomes.append((proc.returncode, proc.stdout, proc.stderr))
    require(outcomes[0] == outcomes[1], f"{label} plain/audit disagreement")
    status, stdout, stderr = outcomes[0]
    require(b"sentinel overwritten" not in stdout + stderr, f"{label} sentinel changed")
    return status, stdout, stderr, dispatch, managed


def check_trace(dispatch, managed, caller, core, check_entries, require):
    hits = check_entries(dispatch, managed, caller, core, NAMES, MEMBERS, SITES, methods=METHODS)
    for edge, count in {
        (INS_CHAR, "IL_0018", "00000000", INS_CHAR, "throw"): 2,
        (INS_CHAR, "IL_001E", "0600484A", "0600484A", "enter"): 28,
        (INS_STR, "IL_002A", "0600484A", "0600484A", "enter"): 12,
        (INS_ARR, "IL_0027", "0600484A", "0600484A", "enter"): 4,
        (INS_PART, "IL_0071", "0600484A", "0600484A", "enter"): 4,
        (INS_SPAN, "IL_0031", "0600484A", "0600484A", "enter"): 3,
        (INS_REP, "IL_0003", "0600194D", "0600194D", "enter"): 9,
        (INS_REP, "IL_0009", "060047F7", "060047F7", "enter"): 9,
        ("060047F7", "IL_0028", "0A000128", "06001CDB", "enter"): 8,
        ("060047F7", "IL_0056", "00000000", "060047F7", "throw"): 2,
        ("060047F7", "IL_0060", "06004853", "06004853", "enter"): 3,
        ("060047F7", "IL_0079", "0600484D", "0600484D", "enter"): 5,
        ("0600484A", "IL_000C", "06004853", "06004853", "enter"): 50,
        ("0600484A", "IL_0018", "0600484D", "0600484D", "enter"): 47,
        ("06004853", "IL_002A", "00000000", "06004853", "throw"): 3,
        ("06004853", "IL_00CF", "06004854", "06004854", "enter"): 30,
        ("06004853", "IL_0107", "0A000203", "06001CE5", "enter"): 24,
        ("06004853", "IL_0134", "0A000203", "06001CE5", "enter"): 24,
        ("06004854", "IL_0009", "2B000B24", "06000606", "enter"): 30,
        ("0600484D", "IL_0048", "06004850", "06004850", "enter"): 20,
        ("06004850", "IL_0012", "0600484E", "0600484E", "enter"): 10,
        ("06000C9D", "IL_0006", "00000000", "06000C9D", "throw"): 1,
        ("06000CA8", "IL_001D", "00000000", "06000CA8", "throw"): 2,
    }.items():
        require(hits[edge] == count, f"wrong insert edge {edge} {hits[edge]} != {count}")


def main():
    parser = argparse.ArgumentParser()
    for name in ("hosts", "runtime", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=HERE.parents[2])
    parser.add_argument("--baseline-hosts", type=Path)
    options = parser.parse_args()
    sys.path.insert(0, str(options.source.resolve() / "tests/compat/bcl_audit"))
    from builder_append import digest, require, table
    from builder_append_slice import check_entries, prepare_fixture
    from scalar_cases import framework

    facade, core = framework(options.runtime.resolve())
    out = options.out.resolve()
    caller, rows = prepare_fixture(
        out, core, HERE / "BuilderInsert.cs.in", "BuilderInsert", NAMES, ("System.Memory",))
    require(rows[4][2:] == ["2632", "2632", "2369", "2484", "3529"], "reference bounds errors")
    require(rows[5][2:] == ["1095", "1095", "1087", "1087", "1095"], "reference capacity errors")
    oracle = out / "oracle.tsv"

    if options.baseline_hosts:
        status, _, stderr, _, managed = run_deps(
            options.baseline_hosts.resolve(), out, caller, [facade, core], "baseline", oracle, require)
        errors = Counter(line.split()[0] for line in stderr.splitlines() if line.startswith(b"Entry::"))
        expected = {b"Entry::CharInsert": 4, b"Entry::TextAndSpan": 4,
                    b"Entry::BoundsError": 5, b"Entry::CapacityError": 3}
        require(status == 1 and errors == expected and
                not any(r[6] in MEMBERS for r in table(managed)), "baseline drift")
        print("baseline 16 known mismatches per host", flush=True)

    hosts = options.hosts.resolve()
    for label, deps in (("linked", [facade, core]), ("reverse", [core, facade])):
        status, stdout, stderr, dispatch, managed = run_deps(hosts, out, caller, deps, label, oracle, require)
        require(not status and not stderr and b"methods=7 rows=35 exceptions=0" in stdout, f"{label} differential")
        check_trace(dispatch, managed, caller, core, check_entries, require)
        print(f"{label} 35 matched per host", flush=True)

    def single_oracle(case_name):
        p = out / f"{case_name}.tsv"
        p.write_text("\t".join(table(oracle)[NAMES.index(case_name)]) + "\n", encoding="ascii")
        return p

    char_oracle = single_oracle("CharInsert")
    rep_oracle = single_oracle("RepeatInsert")

    for label, deps in (("missing-core", [facade]), ("duplicate-core", [facade, core, core])):
        status, _, stderr, dispatch, managed = run_deps(hosts, out, caller, deps, label, char_oracle, require)
        require(status == 1 and stderr.count(b"actual=-2147483648 status=5") == 5 and
                not dispatch.stat().st_size and not managed.stat().st_size, f"{label} preflight refusal")
        print(f"{label} 5 refused per host", flush=True)

    original = core.read_bytes()
    for label, target_oracle, blob, before, after in (
        ("make-chunk", char_oracle, "041F10286706000605507BA210000405507B9F1000047354480006", "54480006", "52480006"),
        ("next-chunk", char_oracle, "03022E1402037BA1100004037BA010000458284E4800062A142A", "4E480006", "50480006"),
        ("replace-copy", char_oracle, "044A284D02002B280302000A", "4D02002B", "4A02002B"),
        ("repeat-guard", rep_oracle, "05728F020070283200002B0228E54700060A", "3200002B", "3300002B"),
    ):
        code = bytes.fromhex(blob)
        require(original.count(code) == 1 and blob.count(before) == 1, f"{label} mutation drift")
        altered = out / label / core.name
        altered.parent.mkdir()
        altered.write_bytes(original.replace(code, bytes.fromhex(blob.replace(before, after, 1))))
        status, _, stderr, dispatch, managed = run_deps(
            hosts, out, caller, [facade, altered], label, target_oracle, require)
        require(status == 1 and stderr.count(b"actual=-2147483648 status=5") == 5 and
                not dispatch.stat().st_size and not managed.stat().st_size, f"{label} preflight refusal")
        print(f"{label} 5 refused per host", flush=True)

    status, stdout, stderr, dispatch, managed = run_deps(hosts, out, caller, [facade, core], "recovered", oracle, require)
    require(not status and not stderr and b"methods=7 rows=35 exceptions=0" in stdout, "recovered differential")
    check_trace(dispatch, managed, caller, core, check_entries, require)
    for stream in ("dispatch", "managed"):
        require(len({digest(out / f"{tag}.{stream}.tsv") for tag in ("linked", "reverse", "recovered")}) == 1,
                f"load order or prior failures changed {stream} trace")
    print("recovered 35 matched per host (byte-identical traces)", flush=True)


if __name__ == "__main__":
    main()
