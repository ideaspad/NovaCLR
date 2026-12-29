"""Reject live WhenAll and WhenAny subscriptions at the invocation boundary."""
import argparse
from collections import Counter
from pathlib import Path
import shutil
import tempfile

from verify import HERE, run


def prepare(work):
    source = work / "fixture"
    source.mkdir()
    shutil.copyfile(HERE / "AsyncDepth.csproj", source / "PendingJoins.csproj")
    shutil.copyfile(HERE / "PendingJoins.cs.in", source / "Program.cs")
    run(work, "dotnet", "build", source / "PendingJoins.csproj", "--artifacts-path", work / "build",
        "-c", "Release", "-m:1", "--nologo", "-p:NuGetAudit=false")
    dll = work / "build/bin/PendingJoins/release/PendingJoins.dll"
    rows, errors = run(work, "dotnet", "--fx-version", "10.0.14", dll)
    expected = [f"PendingJoinCases\t{method}\t-1\t-2\t0\t2147483647\t-2147483648"
                for method in ("All", "Any")]
    if rows != expected or errors:
        raise ValueError(f"Unexpected .NET 10 join results {rows} {errors}")
    (work / "pending.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    return dll


def check(work, native, plain):
    dll = prepare(work)
    for host, traced in ((native, True), (plain, False)):
        summary, errors = run(work, host, dll, "pending.tsv",
                              *(["pending-raw.tsv"] if traced else []), code=1)
        failures = Counter(s.partition(" input=")[0] for s in errors if s.endswith(" status=5"))
        if (summary != ["NovaCLR priority methods=2 rows=10 exceptions=0"] or
                failures != {"PendingJoinCases::All": 5, "PendingJoinCases::Any": 5} or
                len(errors) != 20 or
                sum("pending async operation cannot leave invocation" in s for s in errors) != 10):
            raise ValueError(f"Expected 10 rejected pending joins, got {summary} {errors}")
    print("Both hosts rejected 10 returns with unresolved task joins")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--output", type=Path, help="New directory to retain inputs and traces")
    args = parser.parse_args()
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="nclr-pending-joins-"))
    try:
        check(work, args.native.resolve(strict=True), args.plain.resolve(strict=True))
    except BaseException:
        print("Retained inputs:", work)
        raise
    if not args.output:
        shutil.rmtree(work)
