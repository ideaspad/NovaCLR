"""Check collectible resource lifetimes and the ResourceResolve callback boundary."""

import argparse
import hashlib
from pathlib import Path
import sys
import tempfile

from verify import FX, build, run

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from string_framework import framework_args
sys.path.pop(0)

CASES = ("Reader", "Set", "SetFromReader", "SetFromManager", "Buffered", "Synchronized",
         "Binary", "Text", "Header", "ResolveMissing", "ResolveDefault", "ResolveCollectible",
         "ResolveRequester", "ResolveOnce", "ResolveNested", "ResolveSnapshot", "ResolveManager",
         "ResolveSet")
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)


def verify(work, native):
    catalog = build(work, "payload", "Catalog") / "Catalog/release/Catalog.dll"
    output = build(work, "caller", "ResourceLifetime", f"-p:CatalogImage={catalog}")
    caller = output / "ResourceLifetime/release/ResourceLifetime.dll"
    if (caller.parent / "Catalog.dll").exists():
        raise ValueError("Catalog must be an embedded resource only")
    for path in (catalog, caller):
        print(path.name, "SHA256", hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)

    reference, _ = run(work, "reference", "dotnet", "--fx-version", FX, caller)
    expected = ["\t".join(["ResourceLifetime", method, *(str(x ^ 7) for x in INPUTS)])
                for method in CASES]
    print("Microsoft .NET", *reference, sep="\n", flush=True)
    if reference != [FX, *expected]:
        raise ValueError("resource lifetime or resolver reference assertions failed")

    rows = work / "expected.tsv"
    rows.write_text("\n".join(expected) + "\n", encoding="utf-8", newline="\n")
    if native:
        actual, _ = run(work, "native", native.resolve(strict=True), *framework_args(), caller, rows)
        passes = [f"PASS ResourceLifetime::{name} {len(INPUTS)}" for name in CASES]
        passes.append(f"NovaCLR priority methods={len(CASES)} rows={len(CASES) * len(INPUTS)} exceptions=0")
        if actual != passes:
            raise ValueError(f"unexpected lifetime result {actual}")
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
        with tempfile.TemporaryDirectory(prefix="novaclr-resource-lifetime-") as directory:
            verify(Path(directory).resolve(), args.native)
