"""Run previously verified C# 1 through 7.2 assemblies on the Node Wasm32 C ABI."""

import argparse
import json
from pathlib import Path
import runpy
import shutil

from check_pair import require
from wasm import COMPAT, Toolchain, digest, run, source_digest

EARLY = COMPAT / "language_history/early"
LANGUAGES = ("1", "2", "3", "4", "5", "6", "7", "7.1", "7.2")
CONFIGS = ("Release", "Debug")


def collect(early, pin):
    summary = early / "summary.json"
    require(digest(summary) == pin, "early input summary")
    report = json.loads(summary.read_bytes())
    require(report["reference"] == {"name": "Microsoft.NETCore.App", "version": "10.0.14"}
            and report["sdk"].startswith("10.0.") and len(set(report["hosts"])) == 2
            and report["source"] == digest(EARLY / "Earlier.cs"), "early reference metadata")
    entries = report["assemblies"]
    keys = [(version, config) for version in LANGUAGES for config in CONFIGS]
    require([(r["language"], r["config"]) for r in entries] == keys, "early matrix")
    driver = runpy.run_path(str(EARLY / "verify_early.py"))
    require(driver["LANGUAGES"] == LANGUAGES and len(driver["INPUTS"]) == 5, "early driver")
    inputs = {}
    cases = []
    for (version, config), entry in zip(keys, entries):
        folder = Path(version) / config
        names = ["V" + v.replace(".", "") for v in LANGUAGES[:LANGUAGES.index(version) + 1]]
        require(entry["cases"] == len(names), "early method count")
        for file, key in (("Earlier.dll", "dll"), ("early.tsv", "expected")):
            path = folder / file
            require(digest(early / path) == entry[key], path.as_posix())
            inputs[path.as_posix()] = entry[key]
        lines = (early / folder / "early.tsv").read_text(encoding="utf-8").splitlines()
        rows = [["Earlier", name, *[str(driver["expected"](x)[i]) for x in driver["INPUTS"]]]
                for i, name in enumerate(names)]
        require([s.split("\t") for s in lines] == rows, "independent early expectations")
        cases.append((folder, names))
    return inputs, cases


def verify(tools, early, early_pin, wasm, lib_pin, revision, out):
    lib = wasm / "lib/libnovaclr.a"
    header = wasm / "include/novaclr.h"
    source = COMPAT / "priority/consumer.c"

    def check():
        require(source_digest() == revision, "runtime source digest")
        require(digest(lib) == lib_pin, "Wasm32 library")
        require(digest(header) == digest(COMPAT.parents[1] / "docs/contracts/novaclr.h"), "ABI header")

    check()
    inputs, cases = collect(early, early_pin)
    out.mkdir(parents=True)
    embed = []
    for path, value in inputs.items():
        target = out / path
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(early / path, target)
        require(digest(target) == value, "early input copy")
        embed.extend(["--embed-file", path + "@/" + path])
    shutil.copyfile(source, out / "client.c")
    run(out, tools.env, *tools.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O1",
        "-I", wasm / "include", "-c", "client.c", "-o", "client.o")
    run(out, tools.env, *tools.cxx, "-O1", "-fexceptions", "-sENVIRONMENT=node",
        "-sALLOW_MEMORY_GROWTH", "client.o", lib, *embed, "-o", "client.js")
    client = {name: digest(out / name) for name in ("client.c", "client.js", "client.wasm")}
    outputs = {}
    total = 0
    for folder, names in cases:
        row_count = len(names) * 5
        expected = [f"PASS Earlier::{name} 5" for name in names]
        expected.append(f"NovaCLR priority methods={len(names)} rows={row_count} exceptions=0")
        args = [(folder / file).as_posix() for file in ("Earlier.dll", "early.tsv")]
        raw = run(out, tools.env, tools.node, "client.js", *args)
        result = folder / "wasm.txt"
        (out / result).write_bytes(raw)
        require(raw.decode().splitlines() == expected, "early host " + folder.as_posix())
        outputs[result.as_posix()] = digest(out / result)
        total += row_count
        print(folder.as_posix(), "matched", row_count, flush=True)
    check()
    require(collect(early, early_pin) == (inputs, cases), "early source changed")
    require(total == 450 and len(outputs) == 18, "early totals")
    require(digest(source) == client["client.c"], "C11 client source")
    for table in (inputs, client, outputs):
        require(all(digest(out / k) == v for k, v in table.items()), "early artifact changed")
    report = {"subject": "NovaCLR C ABI Node Wasm32", "early_summary_sha256": early_pin,
              "library": lib_pin, "source_sha256": revision, "client": client,
              "assemblies": len(cases), "rows": total, "inputs": inputs, "outputs": outputs}
    (out / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n",
                                      encoding="utf-8")
    print("C# 1 through 7.2 matched", len(cases), "assemblies", total, "rows")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("early", "wasm", "packs", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    for key in ("early-sha256", "library-sha256", "source-sha256"):
        parser.add_argument("--" + key, required=True)
    args = parser.parse_args()
    verify(Toolchain(args.packs.resolve()), args.early.resolve(), args.early_sha256.lower(),
           args.wasm.resolve(), args.library_sha256.lower(), args.source_sha256.lower(), args.out.resolve())
