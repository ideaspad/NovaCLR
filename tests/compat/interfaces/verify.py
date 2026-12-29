"""Compare .NET 10 interface maps and calls, or closed and generic constrained calls."""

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


def verify(work, native, constrained=False):
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("SDK 10 required")
    project = "Constrained" if constrained else "Oracle"
    run(work, "dotnet", "build", HERE / project / f"{project}.csproj", "-c", "Release",
        "--artifacts-path", work, "--disable-build-servers", "-m:1", "-p:NuGetAudit=false", "-v:q")
    output = work / "bin" / project / "release"
    version, expected = run(work, "dotnet", output / f"{project}.dll").splitlines()
    dll = work / "Counters.dll" if constrained else output / "Interfaces.dll"
    rows = work / ("counters.txt" if constrained else "rows.txt")
    print(f"Microsoft .NET {version}, SDK {sdk}, C# 14, Release, {expected}", flush=True)
    variants = ([work / "Conflicts.dll", output / "GenericSlots.dll", work / "Branches.dll",
                 work / "InvalidConstraint.dll"] if constrained
                else [work / "IAlternate.dll", work / "IAgain.dll"])
    invalid = [work / "UnknownOwner.dll", work / "WrongSlot.dll"] if constrained else []
    for image in (dll, *variants, *invalid):
        print(f"{image.name} SHA256 {hashlib.sha256(image.read_bytes()).hexdigest()}", flush=True)
    if native:
        extra = [work / "conflicts.txt", work / "generic.txt"] if constrained else []
        actual = run(work, native, dll, rows, *variants, *extra, *invalid)
        if actual != expected:
            raise RuntimeError(f"Expected {expected}, got {actual}")
        print(f"TASK-029 NovaCLR {actual} OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--constrained", action="store_true", help="run closed and generic struct calls")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    args = parser.parse_args()
    folder = Path(tempfile.mkdtemp(prefix="NovaCLR-interfaces-"))
    try:
        verify(folder, args.native.resolve(strict=True) if args.native else None, args.constrained)
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(f"{error}. Retained {folder}")
    shutil.rmtree(folder)
