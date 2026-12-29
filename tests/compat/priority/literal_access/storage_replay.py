"""Cross-check address/store exceptions against the exact public literal declarations."""

import argparse
from collections import Counter
import csv
import hashlib
import io
import json
from pathlib import Path

import accept
from verify import HERE, digest, inventory


def require(condition, message):
    if not condition:
        raise ValueError(message)


def combine(storage, table, raw):
    inventory(None)
    report = json.loads((storage / "summary.json").read_bytes())
    original = json.loads((raw / "summary.json").read_bytes())
    require(report["runtime"] == original["runtime"] == "10.0.14", "runtime")
    require(report["hosts"] == original["hosts"] and len(set(report["hosts"].values())) == 2,
            "different host pair")
    require(report["direct_credit"] == 0 and report["fields"] == 46, "direct credit or field count")
    require(accept.summary(raw, original["hosts"]) == original, "raw/load evidence")
    with table.open(encoding="utf-8-sig", newline="") as stream:
        declarations = list(csv.DictReader(stream))
    with (HERE / "fields.tsv").open(encoding="utf-8", newline="") as stream:
        fields = list(csv.reader(stream, delimiter="\t"))
    keys = ["task", "assembly_identity", "type", "name", "signature"]
    indexed = {tuple(row[k] for k in keys): row for row in declarations}
    require(len(indexed) == len(declarations) == len(fields) == 46, "duplicate or missing declaration")
    sites = {}
    for mode in accept.STORAGE:
        run = storage / mode
        evidence = accept.inspect(run, mode)
        require(report["images"][mode] == evidence, mode + " evidence")
        require(evidence["rows"] == report["caught_" + mode] == 230, mode + " count")
        with (run / "sites.tsv").open(encoding="utf-8", newline="") as stream:
            sites[mode] = list(csv.reader(stream, delimiter="\t"))[1::2]
    output = io.StringIO()
    writer = csv.writer(output, lineterminator="\n")
    writer.writerow([*keys, "field_def", "load_member", "exception", "load_catches",
                     "address_method", "address_site", "address_catches",
                     "store_method", "store_site", "store_catches", "direct_credit"])
    for i, field in enumerate(fields):
        row = indexed.get(tuple(field))
        require(row and row["kind"] == "field" and row["caught"] == "5" and
                row["exception"] == "System.MissingFieldException", "missing load " + field[3])
        require(row["load_member"] == f"{0x0A000004 + i:08X}", "member identity")
        combined = [*field, row["field_def"], row["load_member"], row["exception"], row["caught"]]
        for mode, op, offset in (("address", "7F", "IL_0000"), ("store", "80", "IL_0001")):
            owner = accept.STORAGE[mode][0]
            method, site, opcode, member, entry, token = sites[mode][i]
            require((method, site, opcode, member, entry, token) ==
                    (f"{owner}::Load{i:02d}", offset, op, row["load_member"],
                     f"{owner}::F{i:02d}", row["load_method"]), mode + " identity")
            combined.extend([method, site, 5])
        writer.writerow([*combined, 0])
    data = output.getvalue().encode("utf-8")
    return data, {"by_task": dict(Counter(f[0] for f in fields)), "fields": len(fields),
                  "direct_credit": 0, "caught_per_host": {"load": 230, "address": 230, "store": 230},
                  "table_sha256": digest(table), "storage_sha256": digest(storage / "summary.json"),
                  "raw_sha256": digest(raw / "summary.json"), "csv_sha256": hashlib.sha256(data).hexdigest()}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("storage", "table", "raw", "out"):
        parser.add_argument("--" + arg, required=True, type=Path)
    args = parser.parse_args()
    data, summary = combine(args.storage, args.table, args.raw)
    args.out.mkdir(parents=True)
    (args.out / "storage-fields.csv").write_bytes(data)
    (args.out / "storage-summary.json").write_bytes((json.dumps(summary, indent=2) + "\n").encode("ascii"))
    print(summary)
