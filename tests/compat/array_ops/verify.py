"""Generate .NET 10 reference rows, then run the C11 array differential."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent


def run(work, native):
    (work / "reference").mkdir()
    for source in ("ArrayProbe.cs", "ArrayProbe.csproj", "reference/Program.cs",
                   "reference/Reference.csproj"):
        shutil.copyfile(HERE / source, work / source)
    env = {key: value for key, value in os.environ.items() if key.upper() not in {"PLATFORM", "LIB"}}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env,
                                  text=True, timeout=30).strip()
    if not sdk.startswith("10."):
        raise RuntimeError("Requires .NET 10 SDK")
    print("SDK", sdk, flush=True)
    subprocess.run(["dotnet", "build", "reference/Reference.csproj", "-c", "Release",
                    "-p:NuGetAudit=false", "--disable-build-servers", "-m:1", "-v:q"],
                   cwd=work, env=env, check=True, timeout=180)
    binaries = work / "reference/bin/Release/net10.0"
    sample = binaries / "ArrayProbe.dll"
    rows = work / "expected.txt"
    subprocess.run(["dotnet", binaries / "Reference.dll", rows], cwd=work, env=env,
                   check=True, timeout=45)
    for path in (sample, rows):
        print(path.name, hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)
    if native:
        subprocess.run([native.resolve(), sample, rows], cwd=work, check=True, timeout=90)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path, help="retain files in a new directory")
    args = parser.parse_args()
    if args.output:
        work = args.output.resolve()
        work.mkdir()
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-array_ops-")).resolve()
    try:
        run(work, args.native)
    except BaseException:
        print("Retained failed inputs:", work, file=sys.stderr)
        raise
    if not args.output:
        if work.parent != Path(tempfile.gettempdir()).resolve() or work.is_symlink():
            raise RuntimeError("Temporary directory changed")
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
