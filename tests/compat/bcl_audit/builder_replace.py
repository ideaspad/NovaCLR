"""TASK-032/054. Differential and CoreLib IL trace checks for StringBuilder.Replace(char, char).

Run with --hosts DIR --runtime FX --out NEW. Optional --baseline-hosts DIR
verifies the pre-migration ParamName/Range discrepancy. Only NovaCLR receives
private mutated CoreLib copies; the unmodified oracle runs in .NET 10.0.14.
"""

import argparse
from collections import Counter
from pathlib import Path
import subprocess
import sys


HERE = Path(__file__).resolve().parent
NAMES = ["Whole", "Range", "LiveView", "InvalidStart", "InvalidCount", "Null", "Large"]
REPLACE2, REPLACE4 = "06004845", "06004846"
MEMBERS = {REPLACE2: "0A000009", REPLACE4: "0A000014"}
METHODS = {REPLACE2: "Replace", REPLACE4: "Replace"}
# Source method, call offset, physical CoreLib token, normal returns, unwinds.
SITES = [
    ("Whole", "0067", REPLACE2, 5, 0), ("Whole", "0076", REPLACE2, 5, 0), ("Whole", "0089", REPLACE2, 5, 0),
    ("Range", "007F", REPLACE4, 5, 0),
    ("LiveView", "005C", REPLACE2, 2, 0), ("LiveView", "006B", REPLACE4, 3, 0),
    ("InvalidStart", "0031", REPLACE4, 0, 5), ("InvalidStart", "0090", REPLACE4, 5, 0),
    ("InvalidCount", "004D", REPLACE4, 0, 5), ("InvalidCount", "00B1", REPLACE4, 5, 0),
    ("Null", "0016", REPLACE2, 4, 0), ("Null", "002A", REPLACE4, 4, 0),
    ("Large", "004D", REPLACE4, 5, 0),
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
        (REPLACE2, "IL_0005", "060047E5", "060047E5", "enter"): 21,
        (REPLACE2, "IL_000A", REPLACE4, REPLACE4, "enter"): 21,
        (REPLACE4, "IL_0001", "060047E5", "060047E5", "enter"): 58,
        (REPLACE4, "IL_001A", "00000000", REPLACE4, "throw"): 5,
        (REPLACE4, "IL_0036", "00000000", REPLACE4, "throw"): 5,
        (REPLACE4, "IL_007A", "2B00084A", "060019D7", "enter"): 90,
        (REPLACE4, "IL_0081", "2B000B48", "060019F7", "enter"): 90,
        ("060019F7", "IL_0009", "2B000054", "06008110", "service"): 90,
        ("060019F7", "IL_0045", "2B00027E", "06007BAE", "enter"): 90,
        ("060019F7", "IL_004A", "2B0000FF", "06008362", "service"): 90,
        ("060019F7", "IL_0051", "2B00038F", "06008369", "service"): 90,
        ("060019F7", "IL_0057", "2B00038F", "06008369", "service"): 90,
        ("060019F7", "IL_005D", "2B0001DB", "06001EF6", "enter"): 90,
        ("06001EF6", "IL_0000", "06004F37", "06004F37", "service"): 90,
        ("06001EF6", "IL_002A", "0A000076", "0600A2BE", "enter"): 4253,
        ("06001EF6", "IL_0031", "0A00024C", "0600A2CD", "enter"): 4253,
        ("0600A2CD", "IL_0013", "0A001B80", "06002751", "enter"): 4253,
    }.items():
        require(hits[edge] == count, f"wrong replace edge {edge} {hits[edge]} != {count}")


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
    caller, rows = prepare_fixture(out, core, HERE / "BuilderReplace.cs.in", "BuilderReplace", NAMES)
    require(rows[3][2:] == ["2548"] * 5 and rows[4][2:] == ["2604"] * 5, "reference exception bounds")
    oracle = out / "oracle.tsv"

    if options.baseline_hosts:
        status, _, stderr, _, managed = run_deps(
            options.baseline_hosts.resolve(), out, caller, [facade, core], "baseline", oracle, require)
        errors = Counter(line.split()[0] for line in stderr.splitlines() if line.startswith(b"Entry::"))
        require(status == 1 and errors == {b"Entry::InvalidStart": 5, b"Entry::InvalidCount": 5} and
                not any(r[6] in MEMBERS for r in table(managed)), "baseline drift")
        print("baseline 10 known mismatches per host", flush=True)

    hosts = options.hosts.resolve()
    for label, deps in (("linked", [facade, core]), ("reverse", [core, facade])):
        status, stdout, stderr, dispatch, managed = run_deps(hosts, out, caller, deps, label, oracle, require)
        require(not status and not stderr and b"methods=7 rows=35 exceptions=0" in stdout, f"{label} differential")
        check_trace(dispatch, managed, caller, core, check_entries, require)
        print(f"{label} 35 matched per host", flush=True)

    whole_oracle = out / "whole.tsv"
    whole_oracle.write_text("\t".join(table(oracle)[0]) + "\n", encoding="ascii")

    for label, deps in (("missing-core", [facade]), ("duplicate-core", [facade, core, core])):
        status, _, stderr, dispatch, managed = run_deps(hosts, out, caller, deps, label, whole_oracle, require)
        require(status == 1 and stderr.count(b"actual=-2147483648 status=5") == 5 and
                not dispatch.stat().st_size and not managed.stat().st_size, f"{label} preflight refusal")
        print(f"{label} 5 refused per host", flush=True)

    original = core.read_bytes()
    for label, blob, before, after in (
        ("simd-guard", "28374F00062C0A0E04287D09000AE0343A", "2C0A", "2D0A"),
        ("fallback-arm", "02287E02002B2503040628EF03002B2A", "EF03002B", "EE03002B"),
        ("comparer-slot", "0F0104FE160400001B6F801B000A2A", "801B000A", "4C02000A"),
        ("layout", "6D5F4368756E6B50726576696F757300", "7300", "5800"),
    ):
        code = bytes.fromhex(blob)
        require(original.count(code) == 1 and blob.count(before) == 1, f"{label} mutation drift")
        altered = out / label / core.name
        altered.parent.mkdir()
        altered.write_bytes(original.replace(code, bytes.fromhex(blob.replace(before, after, 1))))
        status, _, stderr, dispatch, managed = run_deps(
            hosts, out, caller, [facade, altered], label, whole_oracle, require)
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
