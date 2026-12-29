"""Compare invariant resource lookups and ResourceResolve counts with Microsoft .NET."""

import argparse
import hashlib
from pathlib import Path
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "loaded_resources"))
from lifetime import INPUTS
from verify import FX, build, run

# 100 per callback, then 0 for no set, 15 for the title, or 99 for a caught miss.
# Columns are GetResourceSet(false,false), (false,true), (true,false), (true,true), GetString.
OBSERVED = (
    (200, 299, 200, 299, 199),  # decline
    (200, 299, 115, 115, 115),  # provide on first callback
    (200, 200, 215, 215, 199),  # provide on second callback
    (200, 200, 115, 115, 115),  # always provide
    (200, 299, 200, 299, 199),  # return the requester
)


def verify(work, native):
    catalog = build(work, "payload", "Catalog") / "Catalog/release/Catalog.dll"
    output = build(work, "caller", HERE / "ResourceSets", f"-p:CatalogImage={catalog}")
    caller = output / "ResourceSets/release/ResourceSets.dll"
    if (caller.parent / "Catalog.dll").exists():
        raise ValueError("Catalog must be an embedded resource only")
    for path in (catalog, caller):
        print(path.name, "SHA256", hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)

    reference, _ = run(work, "reference", "dotnet", "--fx-version", FX, caller)
    if not reference or reference[0] != FX:
        raise ValueError(f"unexpected runtime version {reference[:1]}")
    expected = [("Path" + str(i) + str(j), value) for i, row in enumerate(OBSERVED)
                for j, value in enumerate(row)]
    rows = reference[1:]
    for (name, value), row in zip(expected, rows, strict=True):
        fields = ["Probes", name, *(str(x ^ value) for x in INPUTS)]
        if row.split("\t") != fields:
            raise ValueError(f"unexpected Microsoft .NET result for {name}: {row!r}")
    print(f"Microsoft .NET {FX} methods={len(rows)} rows={len(rows) * len(INPUTS)}", flush=True)

    # Feed the original reference output to the unmodified C ABI consumer.
    table = work / "expected.tsv"
    table.write_text("\n".join(rows) + "\n", encoding="utf-8", newline="\n")
    if native:
        actual, _ = run(work, "native", native.resolve(strict=True), caller, table)
        passes = [f"PASS Probes::{name} {len(INPUTS)}" for name, _ in expected]
        passes.append(f"NovaCLR priority methods={len(rows)} rows={len(rows) * len(INPUTS)} exceptions=0")
        if actual != passes:
            raise ValueError(f"unexpected native results {actual!r}")
        print(*actual, sep="\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path, help="path to priority_plain")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.native)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-resource-sets-") as directory:
            verify(Path(directory).resolve(), args.native)
