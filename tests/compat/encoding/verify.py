"""Compare streaming UTF-8 and UTF-16 converters against .NET 10."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def verify(work: Path, native: Path) -> None:
    project = Path(__file__).with_name("EncodingOracle.csproj").resolve()
    env = {**os.environ, "Platform": "AnyCPU", "LIB": "", "DOTNET_CLI_UI_LANGUAGE": "en"}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env, timeout=30, text=True)
    if not sdk.startswith("10."):
        raise RuntimeError("Use .NET 10 SDK")
    print("SDK", sdk.strip(), flush=True)
    subprocess.run(["dotnet", "build", project, "-c", "Release", "--artifacts-path", work,
                    "--nologo", "-maxcpucount:1"], cwd=work, env=env, timeout=120, check=True)
    dll = work / "bin/EncodingOracle/release/EncodingOracle.dll"
    files = [work / name for name in ("rows.txt", "all.bin", "bom.txt", "le.txt", "le.bin",
                                       "be.txt", "be.bin")]
    subprocess.run(["dotnet", dll, *files], cwd=work, env=env, timeout=60, check=True)
    for file in files:
        print(file.name, "SHA-256", hashlib.sha256(file.read_bytes()).hexdigest(), flush=True)
    subprocess.run([native, *files], cwd=work, timeout=120, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    args = parser.parse_args()
    directory = Path(tempfile.mkdtemp(prefix="novaclr-encoding-"))
    try:
        verify(directory, args.native.resolve(strict=True))
    except BaseException:
        print("Retained failed fixture in", directory)
        raise
    shutil.rmtree(directory)
