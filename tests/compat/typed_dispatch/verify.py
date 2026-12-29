"""Build a .NET 10 oracle and compare one DLL against the C++17 native consumer."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent


def run(work, *command):
    env = dict(os.environ)
    env.pop("PLATFORM" if os.name == "nt" else "Platform", None)
    result = subprocess.run(command, cwd=work, env=env, timeout=180, stdout=subprocess.PIPE)
    if result.returncode:
        sys.stderr.buffer.write(result.stdout)
        raise RuntimeError(f"{command[0]} exited {result.returncode}")
    return result.stdout.decode().strip()


def verify(work, native):
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("SDK 10 required")
    run(work, "dotnet", "build", HERE / "Oracle/Oracle.csproj", "-c", "Release",
        "--artifacts-path", work, "--disable-build-servers", "-p:NuGetAudit=false", "-v:q")
    output = work / "bin/Oracle/release"
    version, expected = run(work, "dotnet", output / "Oracle.dll").splitlines()
    dll = output / "Dispatch.dll"
    print(f"Microsoft .NET {version}, SDK {sdk}, C# 14, Release, {expected}", flush=True)
    print(f"Dispatch.dll SHA256 {hashlib.sha256(dll.read_bytes()).hexdigest()}", flush=True)
    if native:
        actual = run(work, native, dll, work / "rows.txt")
        if actual != expected:
            raise RuntimeError(f"Expected {expected}, got {actual}")
        print(f"TASK-029 NovaCLR {actual} OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    args = parser.parse_args()
    folder = Path(tempfile.mkdtemp(prefix="NovaCLR-typed-dispatch-"))
    try:
        verify(folder, args.native.resolve(strict=True) if args.native else None)
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(f"{error}. Retained {folder}")
    shutil.rmtree(folder)
