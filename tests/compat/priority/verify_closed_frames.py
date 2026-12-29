"""Exercise closed enum vectors and tuples in a compact Priority assembly.

python -B verify_closed_frames.py --hosts HOSTS --runtime FX --local CHECKER [--out NEW]
The .NET oracle sees the original C# project. Only NovaCLR receives the
additional signatures and operands checked by the local and enum probes.
"""
import argparse
from pathlib import Path
import shutil
import tempfile

from verify import HERE, run
from verify_closed_enum_vectors import verify as enum_checks


def check(args, work):
    root = work / "priority"
    (root / "oracle").mkdir(parents=True)
    for source in ("Priority.csproj", "ClosedEnumVectors.cs", "TupleGenericCases.cs",
                   "oracle/Oracle.csproj", "oracle/Program.cs"):
        shutil.copyfile(HERE / source, root / source)
    run(work, "dotnet", "build", root / "oracle/Oracle.csproj", "--artifacts-path", work / "artifacts",
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    output = work / "artifacts/bin/Oracle/release"
    dll = output / "Priority.dll"
    result = run(work, "dotnet", "--fx-version", "10.0.14", output / "Oracle.dll")
    cases = work / "cases.tsv"
    keys = [r.split("\t")[:2] for r in cases.read_text(encoding="utf-8-sig").splitlines()]
    if (result != ["10.0.14 36"] or len(set(map(tuple, keys))) != 36
            or sum(k[0] == "TupleGenericCases" for k in keys) != 17
            or sum(k[0] == "ClosedEnumVectorCases" for k in keys) != 19):
        raise ValueError("incomplete .NET reference")
    runtime = args.runtime.resolve(strict=True)
    for host in ("priority_plain", "bcl_audit_host"):
        log = run(work, args.hosts.resolve() / (host + ".exe"), "--load", runtime / "System.Runtime.dll",
                  "--load", runtime / "System.Private.CoreLib.dll", dll, cases)
        (work / (host + ".log")).write_text("\n".join(log) + "\n", encoding="utf-8")
        if (set(log[:-1]) != {f"PASS {owner}::{name} 5" for owner, name in keys}
                or len(log) != 37 or log[-1] != "NovaCLR priority methods=36 rows=180 exceptions=0"):
            raise ValueError(f"incomplete replay by {host}")
    print("PASS two hosts, 36 closed generic entries and 180 inputs")
    print(*run(work, args.local.resolve(strict=True), dll))
    enum_checks(argparse.Namespace(native=args.hosts / "priority_plain.exe", runtime=runtime,
                                   out=work / "enum", cases=cases, dll=dll))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "local"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if args.out:
        args.out.mkdir(parents=True)
        check(args, args.out.resolve())
    else:
        with tempfile.TemporaryDirectory(prefix="nclr-frames-") as temp:
            check(args, Path(temp))


if __name__ == "__main__":
    main()
