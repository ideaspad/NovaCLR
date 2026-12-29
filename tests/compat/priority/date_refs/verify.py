"""Compare a directly referenced date constant getter with virtual dispatch."""
import argparse
import hashlib
from pathlib import Path
import runpy
import tempfile

HERE = Path(__file__).resolve().parent
run = runpy.run_path(str(HERE.parent / "verify.py"))["run"]
ENTRY = "DateRefs::Ticks"


def check_trace(work):
    site, = (work / "sites.tsv").read_text(encoding="ascii").splitlines()
    raw = (work / "raw.tsv").read_text(encoding="ascii").splitlines()
    calls = [(2, "73", 2), (7, "28", 1), (14, "73", 2), (19, "6F", 3), (24, "28", 4)]
    expected = [f"{ENTRY}\tIL_{il:04X}\t{op}\t0A00000{rid}\t{ENTRY}\t06000001"
                for il, op, rid in calls]
    if expected[1] != site or raw != expected * 5:
        raise ValueError(f"date constructor or getter trace changed: {raw[:5]}")
    with (work / "target.tsv").open("x", encoding="ascii", newline="\n") as stream:
        print(*(row for row in raw if row == site), sep="\n", file=stream)
    print("DateRefs raw=25 targets=5 declarations=1")


def verify(work, traced, plain):
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    version, = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
    if version != "10.0.14 1":
        raise ValueError(version)
    files = [work / name for name in ("DateRefs.dll", "cases.tsv", "sites.tsv")]
    before = [path.read_bytes() for path in files]
    print("DateRefs.dll SHA256", hashlib.sha256(before[0]).hexdigest())
    expected = [f"PASS {ENTRY} 5", "NovaCLR priority methods=1 rows=5 exceptions=0"]
    for host, options in ((plain, []), (traced, ["raw.tsv"])):
        if run(work, host, "DateRefs.dll", "cases.tsv", *options) != expected:
            raise ValueError(f"incomplete date host output from {host}")
    if before != [path.read_bytes() for path in files]:
        raise ValueError("reference inputs changed")
    print(expected[-1])
    check_trace(work)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--output", type=Path, help="Fresh directory for reference and traces")
    args = parser.parse_args()
    native, plain = (host.resolve(strict=True) for host in (args.native, args.plain))
    if native.samefile(plain):
        parser.error("use separate traced and plain hosts")
    if args.output:
        directory = args.output.resolve()
        directory.mkdir(parents=True)
        verify(directory, native, plain)
    else:
        with tempfile.TemporaryDirectory(prefix="nclr-date-refs-") as directory:
            verify(Path(directory), native, plain)
