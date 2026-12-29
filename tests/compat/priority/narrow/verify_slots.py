"""Exercise truncation at the storage boundary using IL without explicit conversions."""
import argparse
from pathlib import Path
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from verify import run


def verify_slots(work, traced, plain):
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    oracle = work / "bin/Oracle/release/Oracle.dll"
    if run(work, "dotnet", "--fx-version", "10.0.14", oracle) != ["10.0.14"]:
        raise ValueError("unexpected reference")
    types = ("Boolean", "Char", "Int16", "UInt16", "UInt32")
    expected = [f"PASS Storage::{name} 5" for name in types]
    expected.append("NovaCLR priority methods=5 rows=25 exceptions=0")
    for host in (plain, traced):
        lines = run(work, host, "NarrowSlots.dll", "slots.tsv")
        if lines != expected:
            raise ValueError(f"incomplete narrow slot replay: {lines}")
    print(expected[-1])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    options = parser.parse_args()
    hosts = options.native.resolve(strict=True), options.plain.resolve(strict=True)
    if options.output:
        options.output.mkdir(parents=True)
        verify_slots(options.output.resolve(), *hosts)
    else:
        with tempfile.TemporaryDirectory(prefix="nclr-storage-") as folder:
            verify_slots(Path(folder), *hosts)
