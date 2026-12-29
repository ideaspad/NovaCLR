"""Build the source fixture and replay two independent Microsoft traces."""

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent


def run(work: Path, *args) -> str:
    env = {k: v for k, v in os.environ.items() if k.casefold() != "platform"}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    result = subprocess.run(args, cwd=work, env=env, timeout=150, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
    if result.returncode:
        raise RuntimeError(f"{Path(args[0]).name} exited {result.returncode}\n{result.stdout}")
    return result.stdout.strip()


def prepare(work: Path) -> tuple[Path, Path, Path, str]:
    work = work.resolve()
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("Requires SDK 10")
    run(work, "dotnet", "build", HERE / "Oracle/Oracle.csproj", "-c", "Release",
        "--artifacts-path", work, "--nologo", "-p:NuGetAudit=false")
    output = work / "bin/Oracle/release"
    dll = output / "Statics.dll"
    totals = [0, 0, 0]
    for mode in ("direct", "forward"):
        version, stats = run(work, "dotnet", "--fx-version", "10.0.14",
                             output / "Oracle.dll", mode).splitlines()
        if version != "10.0.14":
            raise RuntimeError("Requires Microsoft .NET 10.0.14")
        counts = list(map(int, stats.split()))
        for i, count in enumerate(counts):
            totals[i] += 2 * count
        print(f"Microsoft .NET {version} SDK {sdk} C# 14 Release {mode} "
              f"calls={counts[0]} rows={counts[1]} errors={counts[2]}", flush=True)
    print("Statics.dll SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    expected = f"replays=4 calls={totals[0]} rows={totals[1]} errors={totals[2]}"
    return dll, work / "direct.txt", work / "forward.txt", expected


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--limits", type=Path, help="check nested initializer failure budgets")
    args = parser.parse_args()
    if args.limits and not args.native:
        parser.error("--limits requires --native")
    with tempfile.TemporaryDirectory(prefix="novaclr-statics-") as folder:
        work = Path(folder)
        dll, direct, forward, expected = prepare(work)
        if args.native:
            actual = run(work, args.native.resolve(strict=True), dll, direct, forward)
            if actual != expected:
                raise RuntimeError(f"Expected {expected}, NovaCLR returned {actual}")
            print(f"NovaCLR C11 {actual} OK")
            if args.limits:
                print(run(work, args.limits.resolve(strict=True), dll))
