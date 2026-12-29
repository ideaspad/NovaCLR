"""Compare the native #US reader against real ldstr returns from .NET 10."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def verify(native: Path, work: Path) -> None:
    def run(*args):
        result = subprocess.run(args, cwd=work, check=True, timeout=120, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                encoding="utf-8", errors="replace",
                                env={**os.environ, "Platform": "AnyCPU", "LIB": "",
                                     "DOTNET_CLI_UI_LANGUAGE": "en"})
        print(result.stdout, end="", flush=True)
        return result.stdout.strip()

    if not run("dotnet", "--version").startswith("10."):
        raise RuntimeError("Use .NET SDK 10")
    project = Path(__file__).resolve().with_name("Literals.csproj")
    run("dotnet", "build", project, "-c", "Release", "--artifacts-path", work)
    dll = work / "bin/Literals/release/Literals.dll"
    print("Literals.dll SHA-256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    run("dotnet", dll)
    run(native, dll, work / "expected.bin")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    args = parser.parse_args()
    directory = Path(tempfile.mkdtemp(prefix="novaclr-user-strings-"))
    try:
        verify(args.native.resolve(strict=True), directory)
    except BaseException as error:
        if isinstance(error, subprocess.CalledProcessError):
            print(error.stdout)
        print("Failed fixture retained in", directory)
        raise
    shutil.rmtree(directory)
