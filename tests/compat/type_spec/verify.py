"""Compare all TypeSpec and MethodSpec rows of a fresh C# 14 assembly."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def verify(work: Path, native: Path) -> None:
    root = Path(__file__).resolve().parent
    env = {**os.environ, "Platform": "AnyCPU", "LIB": "", "DOTNET_CLI_UI_LANGUAGE": "en"}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env, timeout=30, text=True)
    if not sdk.startswith("10."):
        raise RuntimeError("Use .NET 10 SDK")
    print("SDK", sdk.strip(), flush=True)
    for project in ("Shapes", "Oracle"):
        subprocess.run(["dotnet", "build", root / f"{project}.csproj", "-c", "Release",
                        "--artifacts-path", work, "--nologo"], cwd=work, env=env, check=True, timeout=120)
    dll = work / "bin/Shapes/release/Shapes.dll"
    output = work / "expected.txt"
    print("Shapes.dll SHA-256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    subprocess.run(["dotnet", work / "bin/Oracle/release/Oracle.dll", dll, output],
                   cwd=work, env=env, check=True, timeout=60)
    subprocess.run([native, dll, output], cwd=work, check=True, timeout=60)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    args = parser.parse_args()
    directory = Path(tempfile.mkdtemp(prefix="novaclr-type-spec-"))
    try:
        verify(directory, args.native.resolve(strict=True))
    except BaseException:
        print("Failed fixture retained in", directory)
        raise
    shutil.rmtree(directory)
