"""Generate .NET 10 delegate reference lists in isolation, then run the native comparison."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent


def verify(work, native):
    for source in ("Oracle.csproj", "Program.cs"):
        shutil.copyfile(HERE / source, work / source)
    env = os.environ.copy()
    env.pop("LIB", None)
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, text=True, timeout=30).strip()
    if not sdk.startswith("10."):
        raise RuntimeError(f"expected .NET 10 SDK, found {sdk}")
    subprocess.run(["dotnet", "build", "Oracle.csproj", "-c", "Release", "--nologo", "-v:q",
                    "-p:NuGetAudit=false", "-p:Platform=AnyCPU", "--disable-build-servers"],
                   check=True, cwd=work, env=env, timeout=180)
    reference = work / "cases.txt"
    subprocess.run(["dotnet", "bin/Release/net10.0/Oracle.dll", reference],
                   check=True, cwd=work, timeout=60)
    digest = hashlib.sha256(reference.read_bytes()).hexdigest()
    print(f"SDK {sdk}, reference SHA-256 {digest}", flush=True)
    subprocess.run([native, reference], cwd=work, check=True, timeout=90)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--native", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="novaclr-delegates-") as directory:
        verify(Path(directory), args.native.resolve(strict=True))


if __name__ == "__main__":
    main()
