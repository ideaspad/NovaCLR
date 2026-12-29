"""Reconcile external Sum calls in the frozen Priority run, from the checkout root.

Pass the directory holding Priority.dll, cases.tsv and trace.tsv as --inputs.
--capture is a run_hosts output directory for the acceptedH build. This reports
the frozen native baseline, not a conformance verdict or an IL migration.
"""
import argparse
from collections import Counter
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path.cwd() / "tools/compat/bcl_audit"))
import report
from report import ARCHIVE, digest, priority, require

SUMMARY = "2a49cff32c72e6f42a571a9b1208ae3419b479232165d565320250e4b53b5ead"
EVIDENCE = "dd99299090f4d7a658135bd446eb33dc49bd7d79c13ba01ee48f497e7f17054a"
DISPATCH = "fa054ed88fd916eb85d7c8820804294e50cde2feba6fe2b7303d17e12a8b724d"
MANAGED = "9a6adff6671f2f41f1eac9a9eea478ce45aa8001acb097a0167f076b5b9ee475"
INT_SUM = ("System.Linq, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a",
           "System.Linq.Enumerable",
           "cc=00 arity=0 required=1 (class [System.Runtime]System.Collections.Generic.IEnumerable`1<Int32>)->Int32")


def declarations(rows):
    result = {}
    for row in rows:
        if row["name"] != "Sum" or row["source"] != "compat_priority":
            continue
        require(row["level"] == "MANAGED_CASE" and row["kind"] == "method" and
                row["member_ref"] == "Sum" and row["signature"] == row["call_signature"],
                "invalid Sum witness")
        key = row["assembly_identity"], row["type"], row["signature"]
        require(key not in result, "duplicate declaration")
        result[key] = row["task"]
    require(Counter(result.values()) == {"TASK-040": 42, "TASK-034": 8} and
            result.get(INT_SUM) == "TASK-040", "Sum ownership drift")
    return result


def correlate(calls, sites, owners):
    # A declaration witness is only a single representative. Bind every
    # decoded location, including helper calls and closed MethodSpecs.
    by_location = {(c["method"], c["site"]): c for c in calls if c.get("name") == "Sum"}
    matched = {}
    for row in sites:
        call = by_location.get((row["method"], row["site"]))
        if not call:
            continue
        key = call["identity"], call["type"], call["signature"]
        require(key in owners and call["token"] == row["token"] and
                priority.site(call) == (row["caller"] + "#" + row["method"], row["site"],
                                        row["opcode"], row["binding"]), "Sum identity mismatch")
        trace = tuple(row[k] for k in priority.TRACE)
        require(trace not in matched, "duplicate Sum site")
        matched[trace] = key
    require(set(matched.values()) == set(owners), "missing observed declaration")
    seen = {(r[5], r[1]) for r in matched}
    missed = [(c["caller"], c["site"]) for k, c in by_location.items() if k not in seen]
    require(missed == [("Grouping32Cases::Bounds", "IL_0055")], "unvisited Sum sites changed")
    return matched


def count_dispatch(lines, sites, names):
    counts = Counter()
    for line in lines:
        trace = tuple(line.rstrip().split("\t"))
        if trace not in sites:
            continue
        after = next(lines, "").rstrip().split("\t")
        require(len(after) == 6 and after[:2] == list(trace[:2]) and after[4:] == list(trace[4:]),
                "unpaired Sum dispatch")
        index = int(after[2], 16) - 65536
        require(0 < index < len(names), "expected native Sum dispatch")
        counts[trace, names[index] + "/" + after[3]] += 1
    require({r for r, _ in counts} == sites.keys(), "missing Sum dispatch")
    return counts


def verify(sites, counts):
    affected = {r for r in sites if sites[r] == INT_SUM}
    require(len(sites) == 174 and counts.total() == 864, "Sum totals changed")
    require(len(affected) == 18 and len({r[4] for r in affected}) == 14 and
            all(counts[r, "LinqArray/00000006"] == 5 for r in affected) and
            sum(n for (r, _), n in counts.items() if r in affected) == 90,
            "Int32 Sum dispatch changed")
    return affected


def run(inputs, capture):
    summary = report.baseline.read_json(ARCHIVE / "priority-summary.json", SUMMARY)
    for name, key in [("Priority.dll", "dll"), ("cases.tsv", "cases"), ("trace.tsv", "trace"),
                      ("priority-sites.csv", "sites")]:
        root = ARCHIVE if key == "sites" else inputs
        require(digest(root / name) == summary[key + "_sha256"], "wrong " + name)
    require(digest(ARCHIVE / "evidence.csv") == EVIDENCE, "wrong declaration witnesses")
    expected = [f"PASS {entry} 5" for entry in summary["entries"]]
    expected.append("NovaCLR priority methods=7114 rows=35570 exceptions=0")
    for host in ("audit", "plain"):
        require((capture / (host + ".log")).read_text(encoding="utf-8").splitlines() == expected
                and not (capture / (host + ".err")).stat().st_size, "host results drift")
    require(digest(capture / "audit.tsv") == DISPATCH and digest(capture / "managed.tsv") == MANAGED,
            "expected acceptedH streams")
    report.check_builtin(Path.cwd())
    enum = (Path("src/vm/typed/plan.h").read_text(encoding="utf-8")
            .split("enum class Builtin : uint16_t {")[1].split("};")[0])
    names = [v.strip() for v in enum.strip().rstrip(",").split(",")]
    owners = declarations(report.rows(ARCHIVE / "evidence.csv"))
    with tempfile.TemporaryDirectory() as tmp:
        calls = priority.inspect(inputs / "Priority.dll", Path(tmp) / "reader")
    sites = correlate(calls, report.rows(ARCHIVE / "priority-sites.csv"), owners)
    with (capture / "audit.tsv").open(encoding="utf-8") as stream:
        counts = count_dispatch(stream, sites, names)
    affected = verify(sites, counts)
    print("owner", "assembly", "type", "signature", *priority.TRACE, "native", "visits", "target", sep="\t")
    for (trace, handler), n in sorted(counts.items()):
        key = sites[trace]
        print(owners[key], *key, *trace, handler, n, int(trace in affected), sep="\t")
    print("PASS Sum declarations=50 sites=174 visits=864 unvisited=Grouping32Cases::Bounds/IL_0055"
          " Int32Enumerable declarations=1 entries=14 sites=18 visits=90", file=sys.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--inputs", type=Path, required=True)
    parser.add_argument("--capture", type=Path, required=True)
    args = parser.parse_args()
    run(args.inputs, args.capture)
