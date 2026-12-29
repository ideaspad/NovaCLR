"""Compare class and interface generic virtual method targets and actual calls with .NET 10."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent


def run(work, *args):
    env = os.environ.copy()
    env.pop("PLATFORM" if os.name == "nt" else "Platform", None)
    process = subprocess.run(args, env=env, cwd=work, stdout=subprocess.PIPE, timeout=180)
    if process.returncode:
        sys.stderr.buffer.write(process.stdout)
        raise RuntimeError(f"{args[0]} exited {process.returncode}")
    return process.stdout.decode().strip()


def verify(work, native):
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("SDK 10 required")
    run(work, "dotnet", "build", HERE / "Oracle/Oracle.csproj", "-c", "Release",
        "--artifacts-path", work, "--disable-build-servers", "-m:1", "-p:NuGetAudit=false", "-v:q")
    output = work / "bin/Oracle/release"
    version, expected = run(work, "dotnet", output / "Oracle.dll").splitlines()
    dll = output / "Virtual.dll"
    print(f"Microsoft .NET {version}, SDK {sdk}, C# 14, Release, {expected}", flush=True)
    print(f"Virtual.dll SHA256 {hashlib.sha256(dll.read_bytes()).hexdigest()}", flush=True)
    variants = [work / "IAlternative.dll", work / "IReabstract.dll"]
    for variant in variants:
        print(f"{variant.name} SHA256 {hashlib.sha256(variant.read_bytes()).hexdigest()}", flush=True)
    if native:
        actual = run(work, native.resolve(strict=True), dll, work / "rows.txt", *variants)
        if actual != expected:
            raise RuntimeError(f"Expected {expected}, got {actual}")
        print(f"TASK-029 NovaCLR {actual} OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    args = parser.parse_args()
    folder = Path(tempfile.mkdtemp(prefix="NovaCLR-class-gvm-"))
    try:
        verify(folder, args.native)
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(f"{error}. Retained {folder}")
    shutil.rmtree(folder)
