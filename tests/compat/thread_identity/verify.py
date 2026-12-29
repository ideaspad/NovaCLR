"""Compare physical identity and nested execution on a dedicated worker with .NET 10."""

import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
LABELS = ("main", "main-nested", "main-return", "worker", "worker-nested",
          "worker-return", "worker-suppressed", "worker-again", "main-again")


def run(work, *command, timeout=60):
    result = subprocess.run(command, cwd=work, capture_output=True, encoding="utf-8",
                            errors="replace", timeout=timeout)
    if result.returncode:
        raise RuntimeError(f"{command} exited {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result.stdout.splitlines()


def verify(work, native, repeat):
    for name in ("Reference.csproj", "Program.cs", "probe/Probe.csproj", "probe/Probe.cs"):
        (work / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(HERE / name, work / name)
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    sdk = run(work, "dotnet", "--version")[-1]
    if sdk != "10.0.403":
        raise ValueError(f"Expected SDK 10.0.403, got {sdk}")
    run(work, "dotnet", "build", "Reference.csproj", "-m:1", "-c", "Release", "--disable-build-servers",
        "-p:NuGetAudit=false", "-o", "out", timeout=300)
    reference = work / "out/Reference.dll"
    probe = work / "out/Probe.dll"
    print(f"SDK {sdk}, framework 10.0.14", flush=True)
    for asset in (reference, probe, native):
        print(f"{asset.name} {hashlib.sha256(asset.read_bytes()).hexdigest()}", flush=True)
    for iteration in range(1, repeat + 1):
        expected = run(work, "dotnet", "--fx-version", "10.0.14", reference)
        if tuple(row.partition(" ")[0] for row in expected) != LABELS:
            raise ValueError(f"round {iteration}, incomplete reference {expected!r}")
        actual = run(work, native, probe)
        if len(actual) != len(expected):
            raise ValueError(f"round {iteration}, incomplete native trace {actual!r}")
        for row, (left, right) in enumerate(zip(expected, actual, strict=True), 1):
            if left != right:
                raise ValueError(f"round {iteration}, row {row}, .NET {left!r}, native {right!r}")
    print(f"Thread identity OK, {repeat} rounds of {len(LABELS)} observations and native checks")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--repeat", type=int, default=3)
    args = parser.parse_args()
    if args.repeat < 1:
        parser.error("--repeat must be positive")
    with tempfile.TemporaryDirectory(prefix="novaclr-identity-") as temp:
        verify(Path(temp), args.native.resolve(strict=True), args.repeat)
