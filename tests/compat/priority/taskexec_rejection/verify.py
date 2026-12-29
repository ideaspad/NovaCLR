"""Check invocation-local TaskCompletionSource fields across a persistent object graph."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -(1 << 31), (1 << 31) - 1)
# Use a single context per consumer. Recover replaces expired fields without
# reading them and leaves another expired graph for the following invocation.
ORDER = ("Seed", "Direct", "Recover", "Nested", "Recover")
REJECT = {"Direct", "Nested"}


def check_host(work, host, image, traced):
    args = ["raw.tsv"] if traced else []
    result = subprocess.run([host, image, "checks.tsv", *args], cwd=work, stdin=subprocess.DEVNULL,
                            capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=120)
    (work / (host.stem + ".stdout")).write_text(result.stdout, encoding="utf-8")
    (work / (host.stem + ".stderr")).write_text(result.stderr, encoding="utf-8")
    summary = [f"PASS TaskSourceGuard::{method} 5" for method in ORDER if method not in REJECT]
    summary.append("NovaCLR priority methods=5 rows=25 exceptions=0")
    expected = []
    for method in ORDER:
        if method in REJECT:
            for value in INPUTS:
                expected.append(f"TaskSourceGuard::{method} input={value} expected=0 actual=-2147483648 status=5")
                expected.append(r"  invoke: 0x06[0-9A-Fa-f]{6} IL_[0-9A-Fa-f]{4}: "
                                r"task source belongs to another invocation "
                                rf"\[TaskSourceGuard\.dll!TaskSourceGuard\.{method}\]")
    lines = result.stderr.splitlines()
    if (result.returncode != 1 or result.stdout.splitlines() != summary or len(lines) != len(expected) or
            any(not re.fullmatch(pattern, line) for pattern, line in zip(expected, lines))):
        raise ValueError(f"{host.name} failed ({result.returncode})\n{result.stdout}\n{result.stderr}")
    if traced:
        # Prove each rejection reached the new, same-shaped source allocation.
        allocated = []
        for row in (work / "raw.tsv").read_text(encoding="ascii").splitlines():
            caller, _, op, _, entry, _ = row.split("\t")
            if caller == "TaskSourceGuard::Fresh" and op == "73":
                allocated.append(entry)
        if allocated != [f"TaskSourceGuard::{name}" for name in ORDER for _ in range(3 * len(INPUTS))]:
            raise ValueError(f"unexpected allocation order {allocated}")
    print(f"{host.stem} rejected=10 status=5 seed=5 recovered=10")


def verify(work, native, plain):
    # This tests a NovaCLR lifetime boundary. Compile the DLL without invoking
    # a framework CLR to produce expected results for the rejected calls.
    subprocess.run(["dotnet", "build", HERE / "TaskSourceGuard.csproj", "--artifacts-path", work, "-c", "Release",
                    "--nologo", "-m:1", "-p:NuGetAudit=false"], cwd=work, check=True, timeout=240)
    image = work / "bin/TaskSourceGuard/release/TaskSourceGuard.dll"
    with (work / "checks.tsv").open("x", encoding="ascii", newline="\n") as stream:
        for name in ORDER:
            expected = (0,) * len(INPUTS) if name in REJECT else INPUTS
            print("TaskSourceGuard", name, *expected, sep="\t", file=stream)
    check_host(work, plain, image, False)
    check_host(work, native, image, True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    native, plain = (host.resolve(strict=True) for host in (args.native, args.plain))
    if native.stem != "compat_priority" or plain.stem != "priority_plain":
        parser.error("use the instrumented and plain NovaCLR priority consumers")
    if args.output:
        folder = args.output.resolve()
        folder.mkdir(parents=True)
        verify(folder, native, plain)
    else:
        with tempfile.TemporaryDirectory(prefix="nclr-taskexec-rejection-") as folder:
            verify(Path(folder), native, plain)
