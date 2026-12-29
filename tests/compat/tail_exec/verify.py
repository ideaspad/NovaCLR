"""Build the .NET 10 reference in isolation and replay it through the C ABI."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def verify(work, native):
    here = Path(__file__).resolve().parent
    for filename in ("TailOracle.csproj", "Program.cs"):
        shutil.copyfile(here / filename, work / filename)
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env,
                                  text=True, timeout=30).strip()
    if not sdk.startswith("10.0."):
        raise ValueError(f"expected .NET 10 SDK, got {sdk}")
    print(f"SDK {sdk}", flush=True)
    subprocess.run(["dotnet", "build", "TailOracle.csproj", "-c", "Release", "-m:1",
                    "-p:NuGetAudit=false", "--disable-build-servers", "-v:q"],
                   cwd=work, env=env, check=True, timeout=180)
    subprocess.run(["dotnet", "bin/Release/net10.0/TailOracle.dll"],
                   cwd=work, env=env, check=True, timeout=60)
    for filename in ("TailExec.dll", "TailInvalid.dll"):
        print(filename, hashlib.sha256((work / filename).read_bytes()).hexdigest(), flush=True)
    if native:
        subprocess.run([native.resolve(), "TailExec.dll", "reference.tsv", "TailInvalid.dll"],
                       cwd=work, check=True, timeout=70)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, help="compiled C11 executable")
    parser.add_argument("--output", type=Path, help="retain inputs in a new directory")
    args = parser.parse_args()
    if not args.native and not args.output:
        parser.error("provide --native or --output")
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.native)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-tail-") as folder:
            verify(Path(folder), args.native)
