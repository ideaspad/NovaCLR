"""Compare managed x64 sizes, offsets, references and copy results."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def verify(work, native, calls):
    project = Path(__file__).resolve().with_name("ValueTypes.csproj")
    env = {**os.environ, "Platform": "AnyCPU", "LIB": "", "DOTNET_CLI_UI_LANGUAGE": "en"}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env, text=True, timeout=30)
    if not sdk.startswith("10."):
        raise RuntimeError("Expected a .NET 10 SDK")
    subprocess.run(["dotnet", "build", project, "--artifacts-path", work, "-c", "Release", "-m:1"],
                   env=env, cwd=work, check=True, timeout=150)
    dll = work / "bin/ValueTypes/release/ValueTypes.dll"
    print("SDK", sdk.strip(), "ValueTypes.dll SHA-256", hashlib.sha256(dll.read_bytes()).hexdigest(),
          flush=True)
    reference = work / "managed.txt"
    steps = work / "calls.txt"
    with reference.open("wb") as output:
        subprocess.run(["dotnet", dll, steps], cwd=work, stdout=output, check=True, env=env, timeout=60)
    print("calls.txt SHA-256", hashlib.sha256(steps.read_bytes()).hexdigest(), flush=True)
    subprocess.run([calls, dll, steps], cwd=work, check=True, timeout=60)
    subprocess.run([native, dll, reference], cwd=work, check=True, timeout=60)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--calls", type=Path, required=True)
    args = parser.parse_args()
    directory = Path(tempfile.mkdtemp(prefix="novaclr-value-layout-"))
    try:
        verify(directory, args.native.resolve(strict=True), args.calls.resolve(strict=True))
    except BaseException:
        print("Failure retained in", directory)
        raise
    shutil.rmtree(directory)
