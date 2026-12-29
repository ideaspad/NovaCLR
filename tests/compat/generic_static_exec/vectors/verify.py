"""Replay the same vector static field operations in Microsoft .NET 10 and NovaCLR."""

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent


def run(work, *args):
    env = {k: v for k, v in os.environ.items() if k.casefold() != "platform"}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    result = subprocess.run(args, cwd=work, env=env, timeout=180, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
    if result.returncode:
        raise RuntimeError(f"{Path(args[0]).name} exited {result.returncode}\n{result.stdout}")
    return result.stdout.strip()


def verify(work, native):
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("requires .NET 10 SDK")
    run(work, "dotnet", "build", HERE / "Oracle/Oracle.csproj", "-c", "Release",
        "--artifacts-path", work, "--nologo", "-m:1", "-p:NuGetAudit=false")
    output = work / "bin/Oracle/release"
    target = output / "ThreadVectors.dll"
    trace = work / "vectors.txt"
    lines = run(work, "dotnet", "--fx-version", "10.0.14", output / "Oracle.dll").splitlines()
    expected = "VectorStatics images=2 phases=25 workers=18 rows=368 faults=1"
    if lines != ["10.0.14", expected] or len(trace.read_text(encoding="utf-8").splitlines()) != 368:
        raise RuntimeError(f"unexpected vector reference {lines!r}")
    print("Microsoft .NET 10.0.14 SDK", sdk, expected, flush=True)
    print("ThreadVectors.dll SHA256", hashlib.sha256(target.read_bytes()).hexdigest(), flush=True)
    if native:
        result = run(work, native.resolve(strict=True), target, trace)
        if result.splitlines() != [
            "PublicVectors contexts=2 images_per_context=2 rows=112 unsupported=16",
            expected,
            "StaticVectorChecks mutated_plans=4 scalar_reentries=32 rejected_borrows=4 char_stores=2"
            " narrow_rejects=8 narrow_stores=4",
        ]:
            raise RuntimeError(f"unexpected replay {result!r}")
        print("NovaCLR", result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--output", type=Path, help="retain inputs in a new directory")
    args = parser.parse_args()
    try:
        if args.output:
            args.output.mkdir(parents=True)
            verify(args.output.resolve(), args.native)
        else:
            with tempfile.TemporaryDirectory(prefix="novaclr-static-vectors-") as folder:
                verify(Path(folder).resolve(), args.native)
    except (OSError, RuntimeError, subprocess.TimeoutExpired) as error:
        print(error, file=sys.stderr)
        raise SystemExit(1)
