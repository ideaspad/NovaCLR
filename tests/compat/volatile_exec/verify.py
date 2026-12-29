"""Build an isolated .NET 10 single-threaded volatile trace and compare an independent C11 consumer."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent


def prepare(work):
    for folder in ("fixture", "reference"):
        (work / folder).mkdir()
        for path in (HERE / folder).iterdir():
            if path.suffix in (".cs", ".csproj"):
                shutil.copyfile(path, work / folder / path.name)
    env = {key: value for key, value in os.environ.items() if key.upper() not in {"PLATFORM", "LIB"}}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env,
                                  text=True, timeout=30).strip()
    if not sdk.startswith("10."):
        raise RuntimeError("need .NET 10 SDK")
    print("SDK", sdk, flush=True)
    subprocess.run(["dotnet", "build", "reference/Reference.csproj", "-c", "Release",
                    "--disable-build-servers", "-p:NuGetAudit=false", "-p:Platform=AnyCPU", "-v:q"],
                   cwd=work, env=env, check=True, timeout=180)
    binaries = work / "reference/bin/Release/net10.0"
    rows = work / "rows.txt"
    subprocess.run(["dotnet", binaries / "Reference.dll", work], cwd=work, env=env,
                   check=True, timeout=45)
    fixture = binaries / "VolatileCases.dll"
    for path in (fixture, rows):
        print(path.name, hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)
    negatives = [work / (name + ".dll") for name in ("name", "namespace", "key", "instance", "i8")]
    return fixture, rows, negatives


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.output:
        work = args.output.resolve()
        work.mkdir()
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-volatile-")).resolve()
    try:
        fixture, rows, negatives = prepare(work)
        if args.native:
            subprocess.run([args.native.resolve(), fixture, rows, *negatives],
                           cwd=work, check=True, timeout=90)
    except BaseException:
        print("Retained failed inputs:", work, file=sys.stderr)
        raise
    if not args.output:
        if work.parent != Path(tempfile.gettempdir()).resolve() or work.is_symlink():
            raise RuntimeError("Temporary directory changed")
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
