"""Check monitor ownership through independent entries in a retained image."""

import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
LABELS = ["start", "worker-foreign", "worker-acquire", "host-foreign", "nested-lazy",
          "host-nested",
          "host-release", "worker-own", "worker-free", "abandon", "host-free",
          "free-lazy", "host-ended",
          "host-fault", "current", "literal"]


def run(work, label, *args, timeout=120):
    result = subprocess.run(args, cwd=work, capture_output=True, timeout=timeout)
    (work / (label + ".out")).write_bytes(result.stdout)
    (work / (label + ".err")).write_bytes(result.stderr)
    if result.returncode:
        text = (result.stdout + result.stderr).decode("utf-8", "replace")
        raise RuntimeError(f"{label} exited {result.returncode}\n{text}")
    # Localized build messages are diagnostics, not observation rows.
    if label == "build":
        return []
    return result.stdout.decode("ascii").splitlines()


def verify(work, host, repeat):
    for name in ("MonitorProbe.csproj", "Program.cs", "Gate.cs"):
        shutil.copyfile(HERE / name, work / name)
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    version = run(work, "sdk", "dotnet", "--version")[-1]
    if version != "10.0.403":
        raise ValueError(f"Expected SDK 10.0.403, got {version}")
    run(work, "build", "dotnet", "build", "MonitorProbe.csproj", "-c", "Release",
        "--disable-build-servers", "-m:1", "-p:NuGetAudit=false", "-o", "out", timeout=360)
    probe = work / "out/MonitorProbe.dll"
    print(f"SDK {version}, framework 10.0.14", flush=True)
    for asset in (probe, host):
        print(asset.name, hashlib.sha256(asset.read_bytes()).hexdigest(), flush=True)
    first = None
    for iteration in range(1, repeat + 1):
        expected = run(work, f"reference-{iteration}", "dotnet", "--fx-version", "10.0.14", probe)
        if [line.partition(" ")[0] for line in expected] != LABELS:
            raise ValueError(f"Incomplete .NET observation {expected!r}")
        if first is not None and first != expected:
            raise ValueError(f"Unstable .NET observations {first!r} {expected!r}")
        first = expected
        actual = run(work, f"native-{iteration}", host, probe)
        for row, (left, right) in enumerate(zip(expected, actual, strict=True), 1):
            if left != right:
                raise ValueError(f"Round {iteration}, row {row}, .NET {left!r}, NovaCLR {right!r}")
        print(f"round {iteration} passed {len(expected)} rows and ABI checks", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--repeat", type=int, default=3)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.repeat < 1:
        parser.error("--repeat must be positive")
    work = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="nova-monitor-"))
    if args.output:
        work.mkdir(parents=True, exist_ok=False)
    print(f"Monitor replay in {work}", flush=True)
    verify(work, args.native.resolve(strict=True), args.repeat)
    if not args.output:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
