"""Replay the complete .NET 10 public literal inventory on Windows and Node."""

import argparse
import hashlib
import json
from pathlib import Path
import runpy

from check_pair import require
from depth_wasm import replay_jobs
from priority_wasm import INPUTS, SOURCE
from supplemental_wasm import fixture_pin
from wasm import Toolchain, digest


def inventory(folder, pin):
    report = folder / "summary.json"
    require(digest(report) == pin, "trusted all_literals summary")
    saved = json.loads(report.read_bytes())
    verifier = runpy.run_path(str(SOURCE / "all_literals/verify.py"))
    manifest = (folder / "inventory.tsv").read_bytes().replace(b"\r\n", b"\n")
    require(hashlib.sha256(manifest).hexdigest() == saved["inventory_sha256_lf"] == verifier["INVENTORY"],
            "public field inventory")
    fields = [row.split("\t") for row in manifest.decode("utf-8").splitlines()]
    require(len(fields) == len({tuple(row[:3]) for row in fields}) == saved["fields"] == 5577,
            "unique public fields")
    require(saved["reference_runtime"] == "10.0.14" and saved["sdk"] == "10.0.403"
            and saved["pack_sha256"] == verifier["SURFACE"]["PACK_HASH"], "reference pack")
    require(saved["verified_fields"] == len(fields) and saved["invocations_per_host"] == len(fields) * len(INPUTS)
            and (folder / "missing.tsv").read_bytes() == b"", "complete native run")
    require(list(saved["batches"]) == [f"Fields{i:03}" for i in range(59)], "batch order")
    files, tables = {}, {}
    for i, (name, batch) in enumerate(saved["batches"].items()):
        subset = fields[i * 96:(i + 1) * 96]
        image, oracle = folder / (name + ".dll"), folder / (name + ".oracle.tsv")
        require(digest(image) == batch["dll"] and digest(oracle) == batch["oracle"], name + " identity")
        require(batch["native"] == batch["plain"] == len(subset), name + " native coverage")
        data, trace = verifier["vectors"](name, subset, oracle.read_text(encoding="ascii").splitlines())
        require(batch["trace_rows"] == batch["verified_trace_rows"] == sum(map(len, trace.values())),
                name + " reference call count")
        files[image.name] = image
        table = folder / (name + ".tsv")
        require(table.read_bytes() == data, name + " CLR reference")
        files[table.name] = table
        tables[name] = data
    require(len({digest(p) for p in files.values() if p.suffix == ".dll"}) == 59, "distinct field assemblies")
    return files, tables


def jobs(folder, tables):
    result = []
    for name, data in tables.items():
        dll, table = name + ".dll", name + ".tsv"
        require((folder / table).read_bytes() == data, name + " copied table")
        count = len(data.splitlines())
        output = [f"PASS {name}::F{i:03} {len(INPUTS)}" for i in range(count)]
        output.append(f"NovaCLR priority methods={count} rows={count * len(INPUTS)} exceptions=0")
        result.append((dll, table, output, []))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("fields", "install", "wasm", "packs", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--fields-sha256", required=True)
    args = parser.parse_args()
    source, folder = args.fields.resolve(), args.out.resolve()
    reference_pin = args.fields_sha256.lower()
    sources, tables = inventory(source, reference_pin)
    tools = Toolchain(args.packs.resolve())
    report = replay_jobs(tools, args.install.resolve(), args.wasm.resolve(), args.sha256.lower(),
                         folder, sources, fixture_pin(sources), lambda d: jobs(d, tables))
    require(inventory(source, reference_pin)[1] == tables, "unchanged field references")
    report.update(fields_summary_sha256=reference_pin, assemblies=len(tables),
                  verified_fields=5577, rows_per_host=5577 * len(INPUTS), direct_credits_added=0)
    (folder / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="ascii")
    print("Windows and Node each matched 5577 public literal fields, 27885 rows in 59 assemblies")


if __name__ == "__main__":
    main()
