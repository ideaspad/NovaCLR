"""Replay managed evidence, cross-check totals and reject single-fault mutations."""
import argparse
import csv
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from managed import reconcile, report, digest, require


def rows(path):
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.DictReader(stream))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    out = parser.parse_args().report
    summary = json.loads((out / "summary.json").read_text(encoding="utf-8"))
    scalar = json.loads((out / "scalar/summary.json").read_text(encoding="utf-8"))
    baseline = rows(out / "scalar/opcodes.csv")
    expected = rows(out / "opcodes.csv")
    manifest = (out / "generated.tsv").read_text(encoding="ascii")
    observed = (out / "observed.tsv").read_text(encoding="ascii")
    require(summary["inputSha256"]["Coverage.dll"] == digest(out / "Coverage.dll"), "fixture drift")
    require(summary["inputSha256"]["novaclr.lib"] == scalar["inputSha256"]["novaclr.lib"], "candidate drift")
    require(summary["rawSha256"] == digest(out / "observed.tsv"), "observation drift")
    require(sum(int(row["totalEvents"]) > 0 for row in expected) == summary["executed"], "coverage drift")
    prefixes = {row["encoding"] for row in baseline if row["prefix"] == "1"}
    require(sum(int(row["totalEvents"]) + int(row["projectedEvents"]) for row in expected
                if row["encoding"] not in prefixes) == scalar["executedEvents"] + summary["managedEvents"],
            "instruction event ledger drift")
    records = json.loads((out / "cases.json").read_text(encoding="utf-8"))

    def replay(raw, definitions=manifest):
        measured = reconcile(baseline, definitions, raw)
        merged = report(baseline, measured)
        require(expected == [{k: str(v) for k, v in item.items()} for item in merged], "row drift")
        require(json.loads(json.dumps(measured)) == records, "trace drift")

    replay(observed)
    lines = observed.splitlines()
    mutations = []

    def edit(tag, index, value):
        copy = lines.copy()
        i = next(n for n, line in enumerate(lines) if line.startswith(tag + "\t"))
        fields = copy[i].split("\t")
        fields[index] = value
        copy[i] = "\t".join(fields)
        mutations.append(("\n".join(copy), manifest))

    edit("return\tM14", 3, "6")
    edit("return\tM14", 4, "3")
    edit("return\tM14", 5, "1:0,1:1,1:1,1:3,")
    edit("return\tM14", 5, "1:0,8:1,1:2,1:3,")
    edit("method\tM14", 3, "1")
    edit("method\tM14", 4, "100663305")
    edit("method\tM14", 5, "1626022A")
    edit("method\tM14", 6, "0:R,2:R,3:R,")
    edit("method\tMFE16", 6, "0:R,5:R,6:R,14:R,19:R,")
    edit("return\tfilter", 5, "1:0,1:68,")
    edit("isolated\tIndirect", 2, "100663300")
    edit("isolated\tVarargs", 3, "execute")
    edit("isolated\tStaticSlot", 7, "0")
    edit("isolated\tOrderedReturn", 7, "0")
    if any(line.startswith("return\tMFE13\t") for line in lines):
        edit("return\tMFE13", 3, "7")
        edit("collections\tMFE13", 2, "2")
        edit("collections\tMFE13", 3, "0")
        edit("collections\tMFE13", 4, "0")
        edit("method\tMFE13", 6, "0:R,5:R,6:R,7:I,8:R,9:R,14:N,21:R,26:R,33:R,38:R,")
        edit("method\tMFE13", 6, "0:R,5:R,6:R,7:I,8:R,9:R,14:R,21:R,26:N,33:R,38:R,")
        moved = lines.copy()
        i = next(i for i, line in enumerate(lines) if line.startswith("return\tMFE13\t"))
        fields = moved[i].split("\t")
        path = fields[5].rstrip(",").split(",")
        # Move the read before the GC frames without changing the number
        # or order of the root method's recorded instructions.
        path.insert(path.index(path[0].split(":")[0] + ":21") + 1, path.pop(-3))
        fields[5] = ",".join(path) + ","
        moved[i] = "\t".join(fields)
        mutations.append(("\n".join(moved), manifest))
    edit("isolated\tShortBuffer", 7, "0")
    if any(line.startswith("return\tMFE0F\t") for line in lines):
        edit("local-bytes\tMFE0F", 2, "25")
        edit("return\tMFE0F", 3, "7")
        edit("method\tMFE0F", 6, "0:I,2:R,3:N,5:I,7:R,12:R,13:R,15:R,20:R,21:R,22:R,")
        edited = lines.copy()
        i = next(i for i, line in enumerate(lines) if line.startswith("return\tMFE0F\t"))
        fields = edited[i].split("\t")
        path = fields[5].rstrip(",").split(",")
        path[5], path[20] = path[20], path[5]
        fields[5] = ",".join(path) + ","
        edited[i] = "\t".join(fields)
        mutations.append(("\n".join(edited), manifest))
    if any(line.startswith("return\tMFE07\t") for line in lines):
        edit("return\tMFE07", 3, "7")
        edit("method\tMFE07", 6, "0:R,5:R,6:N,12:R,17:R,22:R,")
        # Preserve every frame and event count, but move the override before Invoke.
        moved = lines.copy()
        i = next(i for i, line in enumerate(lines) if line.startswith("return\tMFE07\t"))
        fields = moved[i].split("\t")
        path = fields[5].rstrip(",").split(",")
        path[-4:-1] = path[-3:-1] + path[-4:-3]
        fields[5] = ",".join(path) + ","
        moved[i] = "\t".join(fields)
        mutations.append(("\n".join(moved), manifest))
    if any(line.startswith("return\tM52Byte\t") for line in lines):
        edit("return\tM52Byte", 3, "0")
    if any(line.startswith("return\tM5DFloat\t") for line in lines):
        edit("return\tM5DFloat", 3, "7")
    if any(line.startswith("return\tM9C\t") for line in lines):
        edit("return\tM9C", 3, "0")
    if any(line.startswith("transfers\tM01\t") for line in lines):
        edit("transfers\tM01", 4, "0")
    if any(line.startswith("transfers\tMFE14\t") for line in lines):
        edit("transfers\tMFE14", 5, "2")
        edit("return\tMFE14", 5, "1:0,1:1,1:8,1:8,")
    if any(line.startswith("transfers\tM27\t") for line in lines):
        edit("transfers\tM27", 2, "0")
    if any(line.startswith("reject\tM01\t") for line in lines):
        edit("reject\tM01", 9, "1")
    mutations.extend([("\n".join(lines[:-1]), manifest), (observed + lines[-1], manifest),
                      (observed, manifest.replace("FE0026022A", "FE0126022A")),
                      (observed, manifest.replace("FE06030000062A", "FE06040000062A"))])
    for i, (raw, definitions) in enumerate(mutations):
        require(raw.splitlines() != lines or definitions != manifest, f"ineffective mutation {i}")
        try:
            replay(raw, definitions)
        except ValueError:
            continue
        raise RuntimeError(f"accepted invalid evidence {i}")
    replay(observed)
    print(f"TEST-051 managed replay passed, {len(mutations)} mutations rejected, restored sample passed")


if __name__ == "__main__":
    main()
