"""TASK-049 protected visibility supplement to the unchanged TASK-013 baseline."""

import argparse
from collections import Counter
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from assign import KINDS, PACK, PACK_VERSION, SDK, require, write_csv

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "surface"))
from run import PACK_HASH, default_pack, digest, inputs, invoke

ACCESS = ("Family", "FamORAssem", "PublicOnProtected")
COLUMNS = ("type", "members", *KINDS, *ACCESS, "accessor", "accessorOnPublic", "storage")


def build(work):
    for name in ("Signatures.cs", "Surface.csproj"):
        shutil.copyfile(HERE.parent / "surface" / name, work / name)
    shutil.copyfile(HERE / "Protected.cs", work / "Protected.cs")
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    (work / "global.json").write_text(
        json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}), encoding="utf-8")
    invoke(work, "build", "Surface.csproj", "-c", "Release", "-o", "out",
           "-p:Platform=AnyCPU", "-p:NuGetAudit=false", "--configfile", "NuGet.Config")
    return work / "out/Surface.dll"


def scan(work, reader, output, pack):
    refs, hashes, _ = inputs(pack)
    output.mkdir()
    details = output / "protected.jsonl"
    invoke(work, reader, refs, details, output / "protected-fields.jsonl",
           output / "protected-semantics.tsv")
    counts = {name: Counter() for name in hashes}
    assemblies = set()
    seen = set()
    with details.open(encoding="utf-8") as stream:
        for line in stream:
            item = json.loads(line)
            name, kind = item["assembly"], item["kind"]
            if kind == "assembly":
                require(name not in assemblies and item["sha256"] == hashes[name], "wrong assembly")
                assemblies.add(name)
                continue
            require(name in assemblies and item["visibility"] in ACCESS, "unexpected visibility")
            require(kind in (*KINDS, "type", "accessor", "accessorOnPublic", "storage"),
                    "unexpected metadata kind")
            key = (name, item["type"], kind, item["name"], item["signature"])
            require(key not in seen, "duplicate protected declaration")
            seen.add(key)
            counts[name][kind] += 1
            if kind in KINDS:
                counts[name]["members"] += 1
                counts[name][item["visibility"]] += 1
    require(assemblies == hashes.keys(), "incomplete assembly set")
    table = output / "protected.csv"
    write_csv(table, ["assembly", *COLUMNS],
              ([name, *(row[k] for k in COLUMNS)] for name, row in counts.items()))
    total = sum(counts.values(), Counter())
    summary = {
        "format": 1, "scope": "additional-protected-declarations", "pack": PACK, "sdk": SDK,
        "version": PACK_VERSION, "pack_sha256": PACK_HASH, "assemblies": len(hashes),
        "counts": {k: total[k] for k in COLUMNS},
        "csv_sha256": digest(table), "jsonl_sha256": digest(details),
    }
    (output / "protected.json").write_text(json.dumps(summary, indent=2)+"\n",
                                           encoding="utf-8", newline="\n")
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pack", type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    require(not args.out.exists(), "output already exists")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="novaclr-family-") as build_dir, (
            tempfile.TemporaryDirectory(dir=args.out.parent)) as stage:
        work = Path(build_dir)
        output = Path(stage).resolve() / "supplement"
        summary = scan(work, build(work), output, (args.pack or default_pack()).resolve())
        output.rename(args.out)
    print(json.dumps(summary, indent=2))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
        if getattr(error, "stdout", None):
            print(error.stdout, file=sys.stderr)
        sys.exit(f"Protected inventory rejected: {error}")
