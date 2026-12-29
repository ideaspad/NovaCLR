"""Compare isolated .NET Monitor calls with NovaCLR's native monitor component."""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent


def run(work, *cmd, timeout=60):
    proc = subprocess.run(cmd, cwd=work, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          timeout=timeout, encoding="utf-8", errors="replace")
    if proc.returncode:
        raise RuntimeError(f"{cmd} exited {proc.returncode}\n{proc.stdout}\n{proc.stderr}")
    return proc.stdout.splitlines()


def verify(work, native, repeat):
    for name in ("Reference.csproj", "Program.cs"):
        shutil.copyfile(HERE / name, work / name)
    sdk = run(work, "dotnet", "--version")[-1]
    if not sdk.startswith("10."):
        raise ValueError(f".NET SDK 10 required, found {sdk}")
    run(work, "dotnet", "build", "-m:1", "-c", "Release", "-p:Platform=AnyCPU", "-p:NuGetAudit=false",
        "--disable-build-servers", "-o", "out", timeout=180)
    reference = work / "out/Reference.dll"
    print(f"SDK {sdk}, reference={hashlib.sha256(reference.read_bytes()).hexdigest()}, "
          f"native={hashlib.sha256(native.read_bytes()).hexdigest()}", flush=True)
    for iteration in range(1, repeat + 1):
        expected = run(work, "dotnet", reference)
        actual = run(work, native)
        if len(expected) != 22 or len(actual) != len(expected):
            raise ValueError(f"round {iteration}: incomplete results {expected!r} / {actual!r}")
        for left, right in zip(expected, actual, strict=True):
            if left != right:
                raise ValueError(f"round {iteration}: .NET {left!r}, native {right!r}")
    print(f"Monitor differential OK: {repeat} rounds of 22 observations and native root checks")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--repeat", type=int, default=3)
    args = parser.parse_args()
    if args.repeat < 1:
        parser.error("--repeat must be positive")
    with tempfile.TemporaryDirectory(prefix="novaclr-monitor-") as temp:
        verify(Path(temp), args.native.resolve(strict=True), args.repeat)
