"""Compare virtual delegate serialization and audit inaccessible family references separately."""
import argparse
from collections import Counter
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ASSEMBLY = "DelegateAccess.dll"


def run(folder, *args, expect=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    result = subprocess.run(args, cwd=folder, env=env, capture_output=True,
                            timeout=240, encoding="utf-8", errors="replace")
    if result.returncode != expect:
        raise ValueError(f"{args} exited {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result.stdout.splitlines(), result.stderr.splitlines()


def lines(folder, filename):
    return (folder / filename).read_text(encoding="ascii").splitlines()


def verify(folder, native, plain, *, b19=False):
    run(folder, "dotnet", "build", HERE / "Probe.csproj", "--artifacts-path", folder,
        "--nologo", "-m:1", "-c", "Release", "-p:NuGetAudit=false")
    reference = run(folder, "dotnet", "--fx-version", "10.0.14", folder / "bin/Probe/release/Probe.dll")
    if reference != (["10.0.14 13"], []):
        raise ValueError(f"Unexpected .NET reference result {reference}")

    expected_sites = lines(folder, "sites.tsv")
    if len(expected_sites) != 2 or len({row.split("\t")[3] for row in expected_sites}) != 2:
        raise ValueError("Expected two distinct GetObjectData references")
    expected = [f"PASS {row.split()[0]} 5" for row in expected_sites]
    expected.append("NovaCLR priority methods=2 rows=10 exceptions=0")
    for host, trace in ((native, ["raw.tsv"]), (plain, [])):
        actual = run(folder, host, ASSEMBLY, "cases.tsv", *trace)
        if actual != (expected, []):
            raise ValueError(f"Unexpected serialization observation {actual}")
    actual_sites = Counter(lines(folder, "raw.tsv"))
    if any(actual_sites[row] != 5 for row in expected_sites):
        raise ValueError(f"Missing virtual serialization calls {actual_sites}")

    # The wrong blob marks StreamingContext as a class. Before b20 the
    # six-byte intrinsic size guard rejected it ahead of the final fallback.
    mismatch = "unsupported external signature" if b19 else "unbound external method"
    for mode, reason in (("direct", "object builtin requires virtual dispatch"), ("wrong", mismatch)):
        for host, trace in ((native, [mode + ".tsv"]), (plain, [])):
            summary, errors = run(folder, host, mode + ".dll", "cases.tsv", *trace, expect=1)
            if (summary != [expected[-1]] or sum(row.endswith(" status=5") for row in errors) != 10):
                raise ValueError(f"Unexpected {mode} refusal {summary} {errors}")
            for row in expected_sites:
                entry, offset = row.split("\t")[:2]
                if sum(f" {offset}: {reason}" in line and entry.replace("::", ".") in line
                       for line in errors) != 5:
                    raise ValueError(f"Unexpected {mode} refusal site {entry}")
        if (folder / (mode + ".tsv")).read_bytes():
            raise ValueError(f"{mode} reached execution")

    # The illegal and legal callers deliberately share each MemberRef.
    # Only the legal nested sites can contribute positive coverage.
    rejected = [row.split("\t") for row in lines(folder, "rejections.tsv")]
    if (len({row[2] for row in rejected}) != 11 or
            Counter(row[3] for row in rejected) != {"System.InvalidOperationException": 4,
                                                   "System.MethodAccessException": 7}):
        raise ValueError(f"Unexpected CLR rejection evidence {rejected}")
    legal = lines(folder, "family-sites.tsv")
    if (len(legal) != 11 or {row.split("\t")[3] for row in legal} != {row[2] for row in rejected}):
        raise ValueError(f"Missing family references {legal}")
    for group in ("family", "negative"):
        expected = [f"PASS {row.split()[0]}::{row.split()[1]} 5" for row in lines(folder, group + ".tsv")]
        expected.append("NovaCLR priority methods=11 rows=55 exceptions=0")
        for host, trace in ((native, [group + "-raw.tsv"]), (plain, [])):
            actual = run(folder, host, ASSEMBLY, group + ".tsv", *trace)
            if actual != (expected, []):
                raise ValueError(f"Unexpected {group} behavior {actual}")
    counts = Counter(lines(folder, "family-raw.tsv"))
    if any(counts[row] != 5 for row in legal):
        raise ValueError(f"Missing protected call sites {counts}")
    failures = Counter(tuple(row.split("\t")[i] for i in (0, 1, 3)) for row in lines(folder, "negative-raw.tsv"))
    if any(failures[(entry, offset, token)] != 5 for entry, offset, token, _ in rejected):
        raise ValueError(f"Missing access failures {failures}")
    for host, trace in ((native, ["mixed-raw.tsv"]), (plain, [])):
        actual = run(folder, host, ASSEMBLY, "mixed.tsv", *trace)
        expected = ["PASS DelegateAccess::Mixed 5", "NovaCLR priority methods=1 rows=5 exceptions=0"]
        if actual != (expected, []):
            raise ValueError(f"Caller-specific access changed in a shared plan {actual}")
    print("Both hosts passed 10 serialization, 55 authorized, 55 access-error and 5 mixed rows, rejecting 20 variants")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--b19", action="store_true", help="Require the b19 diagnostic for the malformed signature")
    parser.add_argument("--output", type=Path, help="New directory to retain inputs and observations")
    opt = parser.parse_args()
    if opt.output:
        work = opt.output.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="nclr-delegate-access-"))
    try:
        verify(work, opt.native.resolve(strict=True), opt.plain.resolve(strict=True), b19=opt.b19)
    except BaseException:
        print("Retained inputs:", work)
        raise
    if not opt.output:
        shutil.rmtree(work)
