"""TASK-038 native task scheduling and Microsoft .NET 10 reference comparison."""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile


def run(work, *args, timeout=60):
    proc = subprocess.run(args, cwd=work, capture_output=True, timeout=timeout,
                          encoding="utf-8", errors="replace")
    if proc.returncode:
        raise RuntimeError(f"{args} exited {proc.returncode}\n{proc.stdout}\n{proc.stderr}")
    return proc.stdout.splitlines()


def verify(work, native, repeat):
    for name in ("Reference.csproj", "Program.cs"):
        shutil.copyfile(Path(__file__).parent / name, work / name)
    version = run(work, "dotnet", "--version")[-1]
    if not version.startswith("10."):
        raise ValueError(f"Expected .NET SDK 10, found {version}")
    run(work, "dotnet", "build", "-m:1", "-c", "Release", "-p:Platform=AnyCPU", "-p:NuGetAudit=false",
        "--disable-build-servers", "-o", "out", timeout=180)
    reference = work / "out/Reference.dll"
    print(f"SDK {version}, reference={hashlib.sha256(reference.read_bytes()).hexdigest()}, "
          f"native={hashlib.sha256(native.read_bytes()).hexdigest()}", flush=True)
    expected = run(work, "dotnet", "--fx-version", "10.0.14", reference)
    if len(expected) != 379:
        raise ValueError(f"Incomplete .NET trace: {expected!r}")
    for iteration in range(1, repeat + 1):
        actual = run(work, native)
        if len(actual) != len(expected):
            raise ValueError(f"Round {iteration}, incomplete native trace: {actual!r}")
        for idx, (left, right) in enumerate(zip(expected, actual, strict=True), start=1):
            if left != right:
                raise ValueError(f"Round {iteration}, line {idx}: .NET {left!r}, native {right!r}")
    print(f"Native tasks OK: {repeat} rounds, {len(expected)} reference observations each")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--repeat", type=int, default=3)
    args = parser.parse_args()
    if args.repeat < 1:
        parser.error("--repeat must be positive")
    with tempfile.TemporaryDirectory(prefix="novaclr-tasks-") as directory:
        verify(Path(directory), args.native.resolve(strict=True), args.repeat)
