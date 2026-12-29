"""TASK-032/054. Differential and CoreLib IL trace checks for StringBuilder.Append overloads.

Covers Append(StringBuilder), Append(StringBuilder, int, int), Append(bool),
and Append(ReadOnlyMemory<char>). Run with --hosts DIR --runtime FX --out NEW.
Optional --baseline-hosts DIR verifies pre-migration SliceErrors discrepancies.
"""

import argparse
from collections import Counter
from pathlib import Path
import subprocess
import sys


HERE = Path(__file__).resolve().parent
NAMES = ["Builders", "BuilderSlice", "MemoryAndBool", "SliceErrors", "NullAndLarge"]
APP_SB, APP_SBS, APP_BOOL, APP_MEM = "060047EF", "060047F0", "060047F9", "0600480B"
MEMBERS = {APP_SB: "0A000008", APP_SBS: "0A000012", APP_BOOL: "0A000013", APP_MEM: "0A000018"}
METHODS = {tok: "Append" for tok in MEMBERS}
SITES = [
    ("Builders", "0035", APP_SB, 1, 0), ("Builders", "0041", APP_SB, 1, 0),
    ("Builders", "004F", APP_SB, 1, 0), ("Builders", "0059", APP_SB, 3, 0),
    ("BuilderSlice", "0041", APP_SBS, 1, 0), ("BuilderSlice", "0051", APP_SBS, 1, 0),
    ("BuilderSlice", "0061", APP_SBS, 1, 0), ("BuilderSlice", "006D", APP_SBS, 2, 0),
    ("MemoryAndBool", "000F", APP_BOOL, 5, 0), ("MemoryAndBool", "001A", APP_BOOL, 5, 0),
    ("MemoryAndBool", "00A0", APP_MEM, 5, 0),
    ("SliceErrors", "0027", APP_SBS, 0, 1), ("SliceErrors", "0069", APP_SBS, 1, 0),
    ("SliceErrors", "009E", APP_SBS, 0, 1), ("SliceErrors", "00E5", APP_SBS, 1, 0),
    ("SliceErrors", "011A", APP_SBS, 0, 1), ("SliceErrors", "014F", APP_BOOL, 1, 0),
    ("SliceErrors", "0180", APP_SBS, 0, 1), ("SliceErrors", "01C0", APP_SBS, 1, 0),
    ("SliceErrors", "01EF", APP_SBS, 0, 1), ("SliceErrors", "022C", APP_SBS, 1, 0),
    ("NullAndLarge", "004E", APP_SB, 4, 0),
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
        (APP_SB, "IL_0014", "060047F1", "060047F1", "enter"): 8,
        (APP_SBS, "IL_004A", "00000000", APP_SBS, "throw"): 1,
        (APP_SBS, "IL_004F", "060047F1", "060047F1", "enter"): 8,
        ("060047F1", "IL_0008", "060047E3", "060047E3", "enter"): 2,
        ("060047F1", "IL_000D", "060047ED", "060047ED", "enter"): 2,
        ("060047F1", "IL_0032", "00000000", "060047F1", "throw"): 1,
        ("060047F1", "IL_004E", "06004851", "06004851", "enter"): 13,
        ("060047F1", "IL_006A", "060047F5", "060047F5", "enter"): 18,
        ("06000606", "IL_0029", "2B000171", "06000615", "enter"): 4,
        ("06000615", "IL_002A", "060005CB", "060005CB", "service"): 4,
        (APP_BOOL, "IL_0003", "06000D57", "06000D57", "enter"): 11,
        (APP_BOOL, "IL_0008", "060047ED", "060047ED", "enter"): 11,
        (APP_MEM, "IL_0003", "0A00079C", "06001CCB", "enter"): 5,
        (APP_MEM, "IL_0008", "0600480A", "0600480A", "enter"): 5,
        ("06000C9D", "IL_0006", "00000000", "06000C9D", "throw"): 1,
        ("06000CA8", "IL_001D", "00000000", "06000CA8", "throw"): 2,
    }.items():
        require(hits[edge] == count, f"wrong append edge {edge} {hits[edge]} != {count}")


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
        out, core, HERE / "BuilderAppendMore.cs.in", "BuilderAppendMore", NAMES, ("System.Memory",))
    require(rows[3][2:] == ["1616", "1637", "227", "1769", "1611"], "reference slice errors")
    oracle = out / "oracle.tsv"

    if options.baseline_hosts:
        status, _, stderr, _, managed = run_deps(
            options.baseline_hosts.resolve(), out, caller, [facade, core], "baseline", oracle, require)
        errors = Counter(line.split()[0] for line in stderr.splitlines() if line.startswith(b"Entry::"))
        require(status == 1 and errors == {b"Entry::SliceErrors": 5} and
                not any(r[6] in MEMBERS for r in table(managed)), "baseline drift")
        print("baseline 5 known mismatches per host", flush=True)

    hosts = options.hosts.resolve()
    for label, deps in (("linked", [facade, core]), ("reverse", [core, facade])):
        status, stdout, stderr, dispatch, managed = run_deps(hosts, out, caller, deps, label, oracle, require)
        require(not status and not stderr and b"methods=5 rows=25 exceptions=0" in stdout, f"{label} differential")
        check_trace(dispatch, managed, caller, core, check_entries, require)
        print(f"{label} 25 matched per host", flush=True)

    def single_oracle(case_name):
        p = out / f"{case_name}.tsv"
        p.write_text("\t".join(table(oracle)[NAMES.index(case_name)]) + "\n", encoding="ascii")
        return p

    builders_oracle = single_oracle("Builders")
    mem_oracle = single_oracle("MemoryAndBool")

    for label, deps in (("missing-core", [facade]), ("duplicate-core", [facade, core, core])):
        status, _, stderr, dispatch, managed = run_deps(hosts, out, caller, deps, label, builders_oracle, require)
        require(status == 1 and stderr.count(b"actual=-2147483648 status=5") == 5 and
                not dispatch.stat().st_size and not managed.stat().st_size, f"{label} preflight refusal")
        print(f"{label} 5 refused per host", flush=True)

    original = core.read_bytes()
    for label, target_oracle, blob, before, after in (
        ("append-core-cap", builders_oracle, "7223960170283D21000673A00C00067A", "3D210006", "52210006"),
        ("bool-tostring", mem_oracle, "020F0128570D000628ED4700062A", "570D0006", "580D0006"),
        ("memory-span", mem_oracle, "020F01289C07000A280A4800062A", "9C07000A", "9D07000A"),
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
    require(not status and not stderr and b"methods=5 rows=25 exceptions=0" in stdout, "recovered differential")
    check_trace(dispatch, managed, caller, core, check_entries, require)
    for stream in ("dispatch", "managed"):
        require(len({digest(out / f"{tag}.{stream}.tsv") for tag in ("linked", "reverse", "recovered")}) == 1,
                f"load order or prior failures changed {stream} trace")
    print("recovered 25 matched per host (byte-identical traces)", flush=True)


if __name__ == "__main__":
    main()
