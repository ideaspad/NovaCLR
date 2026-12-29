"""Compare the .NET 10 result with NovaCLR extraction from the same release DLL."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def verify(work, native):
    env = {**os.environ, "Platform": "AnyCPU", "LIB": "", "DOTNET_CLI_UI_LANGUAGE": "en"}
    project = Path(__file__).resolve().with_name("FieldData.csproj")
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env, text=True, timeout=30)
    if not sdk.startswith("10."):
        raise RuntimeError("Expected a .NET 10 SDK")
    subprocess.run(["dotnet", "build", project, "--artifacts-path", work, "-c", "Release"],
                   env=env, cwd=work, check=True, timeout=150)
    dll = work / "bin/FieldData/release/FieldData.dll"
    print("SDK", sdk.strip(), "FieldData.dll SHA-256", hashlib.sha256(dll.read_bytes()).hexdigest(),
          flush=True)
    oracle = work / "managed.txt"
    with oracle.open("wb") as output:
        subprocess.run(["dotnet", dll], stdout=output, cwd=work, env=env, check=True, timeout=60)
    subprocess.run([native, dll, oracle], cwd=work, check=True, timeout=60)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    args = parser.parse_args()
    directory = Path(tempfile.mkdtemp(prefix="novaclr-field-data-"))
    try:
        verify(directory, args.native.resolve(strict=True))
    except BaseException:
        print("Failure retained in", directory)
        raise
    shutil.rmtree(directory)
