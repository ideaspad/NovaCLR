"""Check .NET 10 and both NovaCLR hosts against explicit dynamic framework calls."""
import argparse
from collections import Counter
import hashlib
from pathlib import Path
import re
import runpy
import tempfile

HERE = Path(__file__).resolve().parent
run = runpy.run_path(str(HERE.parent / "verify.py"))["run"]
FAMILIES = ("BinaryOperation", "Convert", "CreateInstance", "DeleteIndex", "DeleteMember", "GetIndex",
            "GetMember", "Invoke", "InvokeMember", "SetIndex", "SetMember", "UnaryOperation")
ENTRIES = [f"DynamicRefs::{name}{operation}" for name in FAMILIES for operation in ("Bind", "get_ReturnType")]
ENTRIES.extend(("DynamicRefs::CallInfoEquals", "DynamicRefs::CallInfoGetHashCode"))


def check_trace(work):
    sites = (work / "sites.tsv").read_text(encoding="ascii").splitlines()
    for i, (entry, row) in enumerate(zip(ENTRIES, sites, strict=True), 1):
        caller, offset, op, token, actual, method = row.split("\t")
        if (entry != caller or entry != actual or op != "28" or
                not re.fullmatch(r"IL_[0-9A-F]{4}", offset) or method != f"{0x06000000+i:08X}" or
                token != f"{0x0A000000+i:08X}"):
            raise ValueError(f"bad direct call: {row}")

    raw = (work / "raw.tsv").read_text(encoding="ascii").splitlines()
    selected = []
    for row in raw:
        caller, offset, op, token, entry, method = row.split("\t")
        index = ENTRIES.index(entry)
        if not re.fullmatch(r"IL_[0-9A-F]{4}", offset):
            raise ValueError(f"bad IL offset: {row}")
        allowed = {"0A00001B": "28", "0A00001C": "6F", "0A00001D": "28",
                   "0A00001E": "28", "0A00001F": "28", "0A000020": "73"}
        expected = f"{0x06000001+index:08X}"
        if index < 24:
            family = FAMILIES[index // 2]
            ctor = f"{0x0600001B + 2 * (index // 2) + int(index // 2 > 8):08X}"
            allowed[ctor] = "73"
            if caller == f"Probe{family}::.ctor":
                allowed[f"{0x0A000021+index // 2:08X}"] = "28"
                expected = ctor
            elif caller != entry:
                raise ValueError(f"unexpected caller: {row}")
        elif caller != entry:
            raise ValueError(f"unexpected CallInfo caller: {row}")
        if method != expected:
            raise ValueError(f"wrong MethodDef: {row}")
        if token == f"{0x0A000001+index:08X}":
            selected.append(row)
        elif allowed.get(token) != op:
            raise ValueError(f"unexpected supporting call: {row}")
    if selected != [site for site in sites for _ in range(5)]:
        raise ValueError("direct call sites did not execute on all inputs")
    if any(n != 5 for n in Counter(raw).values()):
        raise ValueError("input-dependent call trace")
    with (work / "target.tsv").open("x", encoding="ascii", newline="\n") as stream:
        print(*selected, sep="\n", file=stream)
    print(f"DynamicRefs raw={len(raw)} targets={len(selected)} declarations={len(sites)}")


def verify(work, traced, plain):
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    version, = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
    if version != "10.0.14 26":
        raise ValueError(version)
    files = [work / name for name in ("DynamicRefs.dll", "cases.tsv", "sites.tsv")]
    before = [path.read_bytes() for path in files]
    print("DynamicRefs.dll SHA256", hashlib.sha256(before[0]).hexdigest())
    expected = [f"PASS {entry} 5" for entry in ENTRIES]
    expected.append("NovaCLR priority methods=26 rows=130 exceptions=0")
    for host, options in ((plain, []), (traced, ["raw.tsv"])):
        if run(work, host, "DynamicRefs.dll", "cases.tsv", *options) != expected:
            raise ValueError(f"incomplete dynamic host output from {host}")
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
    if args.output:
        directory = args.output.resolve()
        directory.mkdir(parents=True)
        verify(directory, native, plain)
    else:
        with tempfile.TemporaryDirectory(prefix="nclr-dynamic-refs-") as directory:
            verify(Path(directory), native, plain)
