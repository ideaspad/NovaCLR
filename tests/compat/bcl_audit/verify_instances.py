"""Verify representative closed instances and compare two independent reachability counts."""
import argparse
from collections import defaultdict
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from instances import Instances, ROOT, require, walk_many
from report import rows
from frozen import reviewed_snapshot

FROZEN = ROOT / "docs/evidence/bcl-054"
CORE = "System.Private.CoreLib"


def output(audit, run, fixture, prefix=False, folder=FROZEN):
    text = StringIO()
    with redirect_stdout(text):
        print("Static sites only", dict(sorted(audit.stats.items())))
        run()
    expected = (folder / fixture).read_text(encoding="utf-8").splitlines()
    if prefix:
        require(len(expected) == 24, "missing candidate sample rows")
    actual = text.getvalue().splitlines()
    require((actual[:len(expected)] if prefix else actual) == expected, f"drift in {fixture}")
    return actual


def verify_reach(audit, table, records, expected_counts):
    # Reverse traversal for a representative InternalCall and QCall, without SCC bitsets.
    seeds = []
    for row in rows(table):
        key = row["module"], row["tokens"]
        if audit.shapes[key][:2] == [0, 0]:
            seeds.append((*key, (), ()))
    callers = defaultdict(set)
    for source in walk_many(seeds, audit.expand, 50000):
        for _, status, target in audit.expand(source):
            if status == "direct":
                callers[target].add(source)
    for token, expected in zip(("06000965", "060080FC"), expected_counts, strict=True):
        node = CORE, token, (), ()
        stack, seen = [node], {node}
        while stack:
            for parent in callers[stack.pop()]:
                if parent not in seen:
                    stack.append(parent)
                    seen.add(parent)
        count = sum(seed in seen for seed in seeds)
        require(count == expected and any(line.startswith(f"{count} {CORE}:{token} ") for line in records),
                f"candidate reach drift {token}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scan", type=Path)
    parser.add_argument("shapes", type=Path)
    parser.add_argument("table", type=Path)
    args = parser.parse_args()
    audit = Instances(args.scan, args.shapes)
    require(sum(audit.stats.values()) == 530824, "missing call sites")
    output(audit, lambda: audit.inspect((CORE, "0600A450", ("Int32",), ()), 50000, 4), "list-instances.txt")
    output(audit, lambda: audit.inspect(("System.Linq", "0600010D", (), ()), 50000, 2), "sum-instances.txt")
    folder, snapshot = reviewed_snapshot(args.table)
    records = output(audit, lambda: audit.candidates(args.table, 50000), "candidate-instances.txt",
                     prefix=True, folder=folder)
    require(len(records) == 4134, "unexpected candidate boundary count")
    # IsNegative is still reachable through Min/Max. Removing its two non-generic
    # roots reduces the reverse counts without removing either closed instance.
    # Keep the expected pairs tied to exact table bytes, including renamed copies.
    counts = {
        "bff794e99144763b5a62e7d3310ea97668ccc6d43ea3cefd12eed8b128eadd26": (7560, 7552),  # bcl-054
        "be626a7a71d9c0cbcd5771e92cb10750a0464f32ee0e3e6fcac048e48e011417": (7560, 7552),  # bcl-phase1
        "3693c92ff55692a4c59f504502266fd7cd6c49338b2dc7983e7796ccba18cd1f": (7560, 7552),  # bcl-phase2
        "2efab760414a8af4e36a7ae3190e7c93cdb21be87c13cf31bc1fdeadb04ede48": (7519, 7511),  # bcl-phase3
        "d029c4ba83d00b0f2658ede24f5fb19972736529e0070c8c159e670ec0cbfe68": (7519, 7511),  # bcl-values
        "ee5cbd6baac18a188c041f77ddd9fb9a80d8643f02544c4bfb59d0b3b0fe58ea": (7517, 7509),  # bcl-scale
        "edc596d28b0fabdd8c8acec54b2d9564ec5ad2464646574cda1e429a84c1be88": (7517, 7509),  # bcl-mixed
        "40137f84d05ea362deecc51ebe0fb4da646a3a69ae258e16e9e3c5f39b5d7cf0": (7515, 7507),  # bcl-signed
    }
    key = snapshot["hashes"]["migration.csv"]
    require(key in counts, "unreviewed reverse counts")
    verify_reach(audit, args.table, records, counts[key])
    print("PASS 530824 sites, List<Int32>, Sum, non-generic candidates and two reverse reachability checks")
