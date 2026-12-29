"""Compare Roslyn's managed function-pointer locals with the public C11 host."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def verify(work, native):
    source = Path(__file__).resolve().parent
    for folder in ("fixture", "Oracle"):
        shutil.copytree(source / folder, work / folder, ignore=shutil.ignore_patterns("bin", "obj"))
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env,
                                  text=True, timeout=30).strip()
    if not sdk.startswith("10.0."):
        raise ValueError(f"expected a .NET 10 SDK, got {sdk}")
    print(f"SDK {sdk}", flush=True)
    subprocess.run(["dotnet", "build", "Oracle/Oracle.csproj", "-c", "Release", "-m:1",
                    "-p:NuGetAudit=false", "--disable-build-servers", "-v:q"],
                   cwd=work, env=env, check=True, timeout=180)
    output = work / "Oracle" / "bin" / "Release" / "net10.0"
    subprocess.run(["dotnet", output / "Oracle.dll"], cwd=work, env=env, check=True, timeout=60)
    assembly = output / "PointerLocals.dll"
    for image in (assembly, work / "Rejected.dll"):
        print(image.name, hashlib.sha256(image.read_bytes()).hexdigest(), flush=True)
    if native:
        subprocess.run([native.resolve(), assembly, "reference.tsv", "Rejected.dll"],
                       cwd=work, check=True, timeout=60)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--output", type=Path, help="retain fixtures in a new directory")
    args = parser.parse_args()
    if not args.native and not args.output:
        parser.error("provide --native or --output")
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.native)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-ptr-local-") as folder:
            verify(Path(folder), args.native)
