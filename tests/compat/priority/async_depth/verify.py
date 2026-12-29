"""Compare real async MoveNext dispatch and bounded lifetime with .NET 10."""
import argparse
from collections import Counter
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ENTRIES = {
    "SuspensionCases": {"Mixed", "Deep", "Delayed", "Fault", "Immediate", "Abandoned"},
    "BuilderCases": {"BeforeResult", "AfterResult", "Faulted", "Configured"},
}
PENDING = "SuspensionCases::Abandoned"


def run(work, *args, code=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    process = subprocess.run(args, capture_output=True, cwd=work, env=env, timeout=180,
                             encoding="utf-8", errors="replace")
    if process.returncode != code:
        raise ValueError(f"{args} exited {process.returncode}\n{process.stdout}\n{process.stderr}")
    return process.stdout.splitlines(), process.stderr.splitlines()


def prepare(work):
    run(work, "dotnet", "build", HERE / "AsyncDepth.csproj", "--artifacts-path", work,
        "-c", "Release", "-m:1", "--nologo", "-p:NuGetAudit=false")
    dll = work / "bin/AsyncDepth/release/AsyncDepth.dll"
    rows, errors = run(work, "dotnet", "--fx-version", "10.0.14", dll)
    cases = {}
    for row in rows:
        owner, method, *values = row.split("\t")
        key = f"{owner}::{method}"
        if (key in cases or len(values) != 5 or any(not -(2**31) <= int(v) < 2**31 for v in values)):
            raise ValueError(f"Invalid reference row {row}")
        cases[key] = row
    if errors or set(cases) != {f"{o}::{m}" for o, methods in ENTRIES.items() for m in methods}:
        raise ValueError(f"Unexpected reference observations {rows} {errors}")
    (work / "pending.tsv").write_text(cases.pop(PENDING) + "\n", encoding="ascii")
    (work / "cases.tsv").write_text("\n".join(cases.values()) + "\n", encoding="ascii")
    return dll, list(cases)


def traces(work):
    machines = {}
    for line in (work / "machines.tsv").read_text(encoding="ascii").splitlines():
        source, caller, token = line.split("\t")
        if not re.fullmatch("06[0-9A-F]{6}", token) or caller in machines:
            raise ValueError(f"Invalid state machine record {line}")
        machines[caller] = source, token
    if sorted(source for source, _ in machines.values()) != ["Hold", "Pass"]:
        raise ValueError(f"Missing async methods {machines}")

    # In these Release bodies the first traced instruction in MoveNext
    # reads the state and runs once per entry. Find its IL offset from the
    # trace, keeping the actual compiler-generated MethodDef identity.
    visits = {}
    for name in ("raw.tsv", "pending-raw.tsv"):
        with (work / name).open(encoding="ascii") as stream:
            for line in stream:
                caller, il, op, _, entry, token = line.rstrip().split("\t")
                if caller in machines:
                    source, method = machines[caller]
                    if method != token:
                        raise ValueError(f"Wrong machine token {line}")
                elif caller == "SuspensionCases+Offset::Apply":
                    source = "Apply"
                else:
                    continue
                visits.setdefault((source, entry), Counter())[int(il[3:], 16), op] += 1
    observed = {}
    for key, counts in visits.items():
        first = min(counts)
        if key[0] != "Apply" and first[1] != "7B":
            raise ValueError(f"Missing state read {key} {counts}")
        observed[key] = counts[first]
    expected = {
        ("Pass", "SuspensionCases::Deep"): 1024 * 2 * 5,
        ("Pass", "SuspensionCases::Mixed"): 2 * 5,
        ("Apply", "SuspensionCases::Mixed"): 256 * 5,
        ("Pass", "SuspensionCases::Immediate"): 5,
        ("Pass", "SuspensionCases::Fault"): 2 * 5,
        ("Pass", PENDING): 5,
        ("Hold", "SuspensionCases::Delayed"): 2 * 5,
    }
    if observed != expected:
        raise ValueError(f"Unexpected activation counts {observed}")


def verify(work, native, plain):
    dll, entries = prepare(work)
    expected = [f"PASS {entry} 5" for entry in entries]
    expected.append("NovaCLR priority methods=9 rows=45 exceptions=0")
    for host, traced in ((native, True), (plain, False)):
        output = run(work, host, dll, "cases.tsv", *(["raw.tsv"] if traced else []))
        if output != (expected, []):
            raise ValueError(f"Unexpected async observations {output}")
        summary, errors = run(work, host, dll, "pending.tsv",
                              *(["pending-raw.tsv"] if traced else []), code=1)
        failures = [s for s in errors if s.startswith(PENDING + " input=")]
        if (summary != ["NovaCLR priority methods=1 rows=5 exceptions=0"] or
                len(failures) != 5 or any(not s.endswith(" status=5") for s in failures) or
                sum("pending async operation cannot leave invocation" in s for s in errors) != 5):
            raise ValueError(f"Pending operation escaped the invocation {summary} {errors}")
    traces(work)
    print("Both hosts passed 45 rows and rejected 5 pending returns, with 1024 awaits and 256 callbacks per chain")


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
        work = Path(tempfile.mkdtemp(prefix="nclr-async-depth-"))
    try:
        verify(work, args.native.resolve(strict=True), args.plain.resolve(strict=True))
    except BaseException:
        print("Retained inputs:", work)
        raise
    if not args.output:
        shutil.rmtree(work)
