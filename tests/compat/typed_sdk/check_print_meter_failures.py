"""Offline negative controls against a completed print-meter run.

Use --output and --reference pointing to the retained output and .NET input
of a trusted, already verified run. Never writes to those directories.
"""
import argparse
import json
from pathlib import Path

from print_meter import compare, sdk


def controls(out, ref):
    observations = json.loads((ref / "reference.json").read_bytes())["observations"]
    rows = (out / "rows.tsv").read_text(encoding="utf-8").splitlines()
    diagnostics = (out / "diagnostics.tsv").read_text(encoding="utf-8").splitlines()

    def check(balances, events):
        compare("\n".join(balances), "\n".join(events), observations)

    def reject(reason, balances=rows, events=diagnostics):
        try:
            check(balances, events)
        except ValueError:
            print("rejected", reason)
            return
        raise AssertionError(f"accepted {reason}")

    check(rows, diagnostics)

    def balance(line, column, value):
        trial = rows.copy()
        parts = trial[line].split("\t")
        parts[2 + column] = str(value)
        trial[line] = "\t".join(parts)
        return trial

    basic = list(map(int, observations["basic"].split("\t")))
    reject("missing final shift", balances=rows[:2])
    reject("cross-shift static leak", balances=balance(1, 0, basic[-1]))
    reject("rollback of charged row", balances=balance(0, 2, basic[1]))
    reject("double charge after retry", balances=balance(2, 3, basic[3] + basic[2] - basic[1]))
    reject("unprocessed pending job", balances=balance(2, 4, basic[3]))
    reject("state lost on scalar overflow", balances=balance(0, 5, 0))
    reject("missing final charge", balances=balance(0, 6, basic[-2]))
    reject("component substituted", balances=[rows[0], "1\tcolor.dll\t" + observations["basic"], rows[2]])

    def alter(phase, operation):
        trial = diagnostics.copy()
        index = next(i for i, row in enumerate(trial) if row.split("\t")[1] == phase)
        trial[index] = operation(trial[index])
        assert trial[index] != diagnostics[index]
        return trial

    reject("missing duplicate destruction", events=diagnostics[:-1])
    reject("stale context accepted", events=alter("old-context", lambda r: r.replace("\t2\t", "\t0\t")))
    reject("stale batch accepted", events=alter("old-batch", lambda r: r.replace("\t2\t", "\t0\t")))
    reject("second context accepted", events=alter("busy", lambda r: r.replace("\t8\t", "\t0\t")))
    reject("wrong failed job", events=alter("batch", lambda r: r.replace("row=1 ", "row=2 ")))
    reject("bogus scalar row", events=alter("scalar", lambda r: r + " row=1 "))
    reject("wrong exception", events=alter("scalar", lambda r: r.replace("OverflowException", "Exception")))
    reject("unrelated failing method", events=alter("batch", lambda r: r.replace("Quota.Charge", "Quota.Read")))
    reject("missing IL location", events=alter("batch", lambda r: r.replace("IL_", "PC_")))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--reference", required=True, type=Path)
    args = parser.parse_args()
    controls(args.output, args.reference)
