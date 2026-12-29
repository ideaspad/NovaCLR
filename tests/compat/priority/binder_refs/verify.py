"""Compare an explicit DynamicMetaObjectBinder.Bind override call with .NET 10."""
import argparse
import hashlib
from pathlib import Path
import re
import runpy
import tempfile

HERE = Path(__file__).resolve().parent
run = runpy.run_path(str(HERE.parent / "verify.py"))["run"]
ENTRY = "BinderRefs::BindConvert"
# MemberRefs in execution order, including support calls for the binder,
# argument collection and expression inspections. Only RID 1 is a target.
CALLS = [2, 4, 2, 5, 2, 2, 3, 6, 1, 8, 7, 9, 10, 11]


def check_trace(work):
    site, = (work / "sites.tsv").read_text(encoding="ascii").splitlines()
    raw = (work / "raw.tsv").read_text(encoding="ascii").splitlines()
    selected = []
    for rid, row in zip(CALLS * 5, raw, strict=True):
        caller, offset, op, token, actual, method = row.split("\t")
        expected_op = {6: "73", 9: "6F"}.get(rid, "28")
        if (caller != ENTRY or actual != ENTRY or method != "06000001" or
                not re.fullmatch(r"IL_[0-9A-F]{4}", offset) or op != expected_op or
                token != f"{0x0A000000 + rid:08X}"):
            raise ValueError(f"unexpected binder trace: {row}")
        if rid == 1:
            selected.append(row)
    if selected != [site] * 5 or raw != raw[:len(CALLS)] * 5:
        raise ValueError("direct binder calls differ across inputs or from the declared call site")
    with (work / "target.tsv").open("x", encoding="ascii", newline="\n") as stream:
        print(*selected, sep="\n", file=stream)
    print(f"BinderRefs raw={len(raw)} targets={len(selected)} declarations=1")


def verify(work, traced, plain):
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    version, = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
    if version != "10.0.14 1":
        raise ValueError(version)
    files = [work / name for name in ("BinderRefs.dll", "cases.tsv", "sites.tsv")]
    before = [path.read_bytes() for path in files]
    print("BinderRefs.dll SHA256", hashlib.sha256(before[0]).hexdigest())
    expected = [f"PASS {ENTRY} 5", "NovaCLR priority methods=1 rows=5 exceptions=0"]
    for host, options in ((plain, []), (traced, ["raw.tsv"])):
        if run(work, host, "BinderRefs.dll", "cases.tsv", *options) != expected:
            raise ValueError(f"incomplete binder host output from {host}")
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
        with tempfile.TemporaryDirectory(prefix="nclr-binder-refs-") as directory:
            verify(Path(directory), native, plain)
