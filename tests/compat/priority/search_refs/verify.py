"""Compare exact Span<char> search calls on .NET 10 and both priority hosts."""
import argparse
import hashlib
from pathlib import Path
import runpy
import tempfile

HERE = Path(__file__).resolve().parent
run = runpy.run_path(str(HERE.parent / "verify.py"))["run"]
ENTRIES = ("SearchRefs::ContainsAny", "SearchRefs::IndexOfAny")
# Offset, opcode, MemberRef RID in execution order. Each target follows
# ToCharArray, the two span constructors and SearchValues.Create.
SETUP = ((0x10, "6F", 3), (0x1A, "73", 4), (0x35, "73", 5), (0x3B, "28", 6))


def check_trace(work):
    sites = (work / "sites.tsv").read_text(encoding="ascii").splitlines()
    raw = (work / "raw.tsv").read_text(encoding="ascii").splitlines()
    expected = []
    for i, (entry, site) in enumerate(zip(ENTRIES, sites, strict=True), 1):
        calls = [
            f"{entry}\tIL_{offset:04X}\t{op}\t{0x0A000000 + rid:08X}\t{entry}\t{0x06000000 + i:08X}"
            for offset, op, rid in (*SETUP, (0x40, "28", i))
        ]
        if calls[-1] != site:
            raise ValueError(f"unexpected writable search site: {site}")
        expected.extend(calls * 5)
    if raw != expected:
        raise ValueError("search trace differs from the ordered support and target calls")
    selected = [row for row in raw if row in sites]
    if selected != [site for site in sites for _ in range(5)]:
        raise ValueError("search targets do not match the declared sites")
    with (work / "target.tsv").open("x", encoding="ascii", newline="\n") as stream:
        print(*selected, sep="\n", file=stream)
    print(f"SearchRefs raw={len(raw)} targets={len(selected)} declarations={len(sites)}")


def verify(work, traced, plain):
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    version, = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
    if version != "10.0.14 2":
        raise ValueError(version)
    files = [work / name for name in ("SearchRefs.dll", "cases.tsv", "sites.tsv")]
    before = [path.read_bytes() for path in files]
    print("SearchRefs.dll SHA256", hashlib.sha256(before[0]).hexdigest())
    expected = [f"PASS {entry} 5" for entry in ENTRIES]
    expected.append("NovaCLR priority methods=2 rows=10 exceptions=0")
    for host, options in ((plain, []), (traced, ["raw.tsv"])):
        if run(work, host, "SearchRefs.dll", "cases.tsv", *options) != expected:
            raise ValueError(f"incomplete search host output from {host}")
        if before != [path.read_bytes() for path in files]:
            raise ValueError(f"reference inputs changed after {host}")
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
        with tempfile.TemporaryDirectory(prefix="nclr-search-refs-") as directory:
            verify(Path(directory), native, plain)
