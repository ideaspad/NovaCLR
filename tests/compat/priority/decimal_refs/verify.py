"""Check the five direct Decimal field loads against .NET 10.0.14."""
import argparse
import hashlib
from pathlib import Path
import runpy
import tempfile

HERE = Path(__file__).resolve().parent
run = runpy.run_path(str(HERE.parent / "verify.py"))["run"]
ENTRIES = [f"DecimalRefs::{name}" for name in ("Zero", "One", "MinusOne", "MaxValue", "MinValue")]


def check_trace(work):
    expected = []
    fields = []
    for i, caller in enumerate(ENTRIES, 1):
        method = f"{0x06000000 + i:08X}"
        field = f"{caller}\tIL_0000\t7E\t{0x0A000001 + i:08X}\t{caller}\t{method}"
        support = f"{caller}\tIL_0005\t28\t0A000001\t{caller}\t{method}"
        fields.append(field)
        expected.extend([field, support] * 5)
    sites = (work / "sites.tsv").read_text(encoding="ascii").splitlines()
    raw = (work / "raw.tsv").read_text(encoding="ascii").splitlines()
    if sites != fields or raw != expected:
        raise ValueError("decimal field or auxiliary GetBits call trace changed")
    with (work / "target.tsv").open("x", encoding="ascii", newline="\n") as stream:
        print(*(row for row in raw if row in sites), sep="\n", file=stream)
    print("DecimalRefs raw=50 targets=25 declarations=5")


def verify(work, traced, plain):
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    version, = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
    if version != "10.0.14 5":
        raise ValueError(version)
    files = [work / name for name in ("DecimalRefs.dll", "cases.tsv", "sites.tsv")]
    before = [path.read_bytes() for path in files]
    print("DecimalRefs.dll SHA256", hashlib.sha256(before[0]).hexdigest())
    expected = [f"PASS {entry} 5" for entry in ENTRIES]
    expected.append("NovaCLR priority methods=5 rows=25 exceptions=0")
    for host, options in ((plain, []), (traced, ["raw.tsv"])):
        if run(work, host, "DecimalRefs.dll", "cases.tsv", *options) != expected:
            raise ValueError(f"incomplete decimal host output from {host}")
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
        with tempfile.TemporaryDirectory(prefix="nclr-decimal-refs-") as directory:
            verify(Path(directory), native, plain)
