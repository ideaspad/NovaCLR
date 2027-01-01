"""Replay one actual measurement and require independent single-fault refusals."""
import argparse
import csv
import json
from pathlib import Path

import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import measure  # noqa: E402


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    parser.add_argument("--root", type=Path, default=measure.HERE.parents[3])
    args = parser.parse_args()
    report = args.report
    lock = args.root.resolve() / "tests/compat/il/win-x64-10.0.14.json"
    measure.require(
        lock.is_file(),
        f"missing framework reference lock {lock}; "
        "run from the repository, an R9+ SDK snapshot, or pass --root PATH",
    )
    measure.require(measure.digest(lock) == measure.PIN, "wrong framework reference")
    scan = json.loads(lock.read_text(encoding="utf-8"))["scan"]["il"]
    with (report / "opcodes.csv").open(encoding="utf-8", newline="") as source:
        rows = list(csv.DictReader(source))
    catalog = {int(r["encoding"], 16): [r["mnemonic"], r["operand"]] for r in rows}
    measure.require(len(rows) == len(catalog) == 219, "missing or repeated opcode")
    cases = measure.carriers(catalog)
    raw = (report / "observed.tsv").read_text(encoding="ascii")
    summary = json.loads((report / "summary.json").read_text(encoding="utf-8"))
    measure.require(summary["rawSha256"] == measure.digest(report / "observed.tsv"), "unexpected raw output")

    def replay(text):
        decoded, records = measure.reconcile(catalog, scan, cases, text)
        measured = measure.report(catalog, scan, decoded, records)
        measure.require(rows == [{k: str(v) for k, v in entry.items()} for entry in measured],
                        "counter drift on replay")

    replay(raw)
    lines = raw.splitlines()
    mutations = []

    def edit(prefix, column, value, name):
        changed = lines.copy()
        i = next(n for n, row in enumerate(lines) if row.startswith(prefix))
        fields = changed[i].split("\t")
        fields[column] = value
        changed[i] = "\t".join(fields)
        mutations.append((name, "\n".join(changed)))

    edit("bodies\t", 1, "1", "truncated framework denominator")
    edit("case\tkernel0\t", 6, "0,14,15,", "skipped branch")
    edit("case\tkernel1\t", 6, "0,1,2,3,9,10,", "operand entered")
    edit("case\tprobe0\t", 3, measure.IMAGES["Kernel"][1], "cross-image same-token substitution")
    edit("case\twrap\t", 8, "0", "incorrect arithmetic")
    edit("case\tshape_FE14\t", 6, "0,", "structural prefix counted as run")
    edit("case\tunderflow\t", 6, "0,", "reject counted as run")
    edit("invoke\t324\t", 2, "1:0,", "discarded generic calls")
    mutations.append(("duplicate record", raw + "\n".join(lines[-1:])))
    mutations.append(("missing record", "\n".join(lines[:-1])))
    mutations.append(("unknown raw encoding", raw + "decoded\t255\t1\n"))
    for name, changed in mutations:
        measure.require(changed.splitlines() != lines, f"ineffective mutation: {name}")
        try:
            replay(changed)
        except ValueError:
            continue
        raise RuntimeError(f"invalid evidence accepted: {name}")
    replay(raw)
    print(f"TEST-051 replay passed, {len(mutations)} mutations rejected, restored sample passed")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, RuntimeError) as error:
        sys.exit(f"TEST-051 replay failed: {error}")
