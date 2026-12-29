"""Compare direct OSPlatform, OperatingSystem and Version MemberRefs on both hosts."""
import argparse
import hashlib
from pathlib import Path
import runpy
import tempfile

HERE = Path(__file__).resolve().parent
run = runpy.run_path(str(HERE.parent / "verify.py"))["run"]
ENTRIES = ("PlatformText", "PlatformHash", "PlatformEquals", "SystemText",
           "VersionText", "VersionHash", "VersionEquals", "VersionCompare")


def check_trace(work):
    sites = (work / "sites.tsv").read_text(encoding="ascii").splitlines()
    raw = (work / "raw.tsv").read_text(encoding="ascii").splitlines()
    expected = (work / "expected.tsv").read_text(encoding="ascii").splitlines()
    if len(sites) != len(ENTRIES) or raw != expected:
        raise ValueError("platform trace changed")
    for rid, (name, row) in enumerate(zip(ENTRIES, sites), 1):
        entry = "PlatformRefs::" + name
        fields = row.split("\t")
        if fields != [entry, fields[1], "28", f"0A{rid:06X}", entry, f"06{rid:06X}"]:
            raise ValueError(row)
    targets = [row for row in raw if row in sites]
    if targets != [site for site in sites for _ in range(5)]:
        raise ValueError("unexpected platform declaration count or order")
    with (work / "target.tsv").open("x", encoding="ascii", newline="\n") as stream:
        print(*targets, sep="\n", file=stream)
    print(f"PlatformRefs raw={len(raw)} targets={len(targets)} declarations={len(sites)}")


def verify(work, traced, plain):
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    version, = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
    if version != "10.0.14 8":
        raise ValueError(version)
    files = [work / name for name in ("PlatformRefs.dll", "cases.tsv", "sites.tsv", "expected.tsv")]
    before = [path.read_bytes() for path in files]
    print("PlatformRefs.dll SHA256", hashlib.sha256(before[0]).hexdigest())
    expected = [f"PASS PlatformRefs::{entry} 5" for entry in ENTRIES]
    expected.append("NovaCLR priority methods=8 rows=40 exceptions=0")
    for host, options in ((plain, []), (traced, ["raw.tsv"])):
        if run(work, host, "PlatformRefs.dll", "cases.tsv", *options) != expected:
            raise ValueError(f"incomplete platform host output from {host}")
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
        with tempfile.TemporaryDirectory(prefix="nclr-platform-refs-") as directory:
            verify(Path(directory), native, plain)
