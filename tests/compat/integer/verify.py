"""Build the .NET 10 oracle, then compare two DLLs through a native C11 process."""

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent


def verify(native: Path | None):
    with tempfile.TemporaryDirectory(prefix="novaclr-integer-") as folder:
        work = Path(folder)

        def run(*args):
            result = subprocess.run(args, cwd=work, timeout=150,
                                    env={**os.environ, "DOTNET_CLI_UI_LANGUAGE": "en"},
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                    encoding="utf-8", errors="replace")
            if result.returncode:
                raise RuntimeError(f"{Path(args[0]).name} exited {result.returncode}\n{result.stdout}")
            return result.stdout.strip()

        sdk = run("dotnet", "--version")
        if not sdk.startswith("10."):
            raise RuntimeError("Requires SDK 10")
        run("dotnet", "build", HERE / "Oracle/Oracle.csproj", "-c", "Release",
            "--artifacts-path", work, "--nologo", "-p:NuGetAudit=false")
        output = work / "bin/Oracle/release"
        version, original, identity = run("dotnet", output / "Oracle.dll").splitlines()
        if not version.startswith("10."):
            raise RuntimeError("Requires Microsoft .NET 10")
        print(f"Microsoft .NET {version}, SDK {sdk}, C# 14, Release", flush=True)
        for dll, expected in [(output / "Integer.dll", original), (work / "Identity.dll", identity)]:
            rows = work / f"{dll.stem}.txt"
            digest = hashlib.sha256(dll.read_bytes()).hexdigest()
            print(f"{dll.name} sha256={digest} {expected}", flush=True)
            if native:
                actual = run(native, dll, rows)
                if actual != expected:
                    raise RuntimeError(f"Expected {expected}, NovaCLR returned {actual}")
                print(f"NovaCLR C11 {dll.name} {actual} OK", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    args = parser.parse_args()
    verify(args.native.resolve(strict=True) if args.native else None)
