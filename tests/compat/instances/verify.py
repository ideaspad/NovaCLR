"""Run the Microsoft oracle alone or compare with the public C11 consumer."""

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent


def verify(native: Path | None):
    with tempfile.TemporaryDirectory(prefix="novaclr-instances-") as folder:
        work = Path(folder)

        def run(*args):
            env = {**os.environ, "DOTNET_CLI_UI_LANGUAGE": "en"}
            env.pop("PLATFORM" if os.name == "nt" else "Platform", None)
            result = subprocess.run(args, cwd=work, timeout=150, env=env, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
            if result.returncode:
                raise RuntimeError(f"{Path(args[0]).name} exited {result.returncode}\n{result.stdout}")
            return result.stdout.strip()

        sdk = run("dotnet", "--version")
        if not sdk.startswith("10."):
            raise RuntimeError("Requires SDK 10")
        run("dotnet", "build", HERE / "Oracle/Oracle.csproj", "-c", "Release",
            "--artifacts-path", work, "--nologo", "-p:NuGetAudit=false")
        output = work / "bin/Oracle/release"
        version, expected = run("dotnet", output / "Oracle.dll").splitlines()
        if not version.startswith("10."):
            raise RuntimeError("Requires Microsoft .NET 10")
        dll = output / "Instances.dll"
        digest = hashlib.sha256(dll.read_bytes()).hexdigest()
        print(f"Microsoft .NET {version} SDK {sdk} C# 14 Release {expected}", flush=True)
        print(f"Instances.dll SHA256 {digest}", flush=True)
        if native:
            actual = run(native, dll, work / "rows.txt", work / "readonly.dll", work / "signed.dll")
            if actual != expected:
                raise RuntimeError(f"Expected {expected}, NovaCLR returned {actual}")
            print(f"NovaCLR C11 {actual} OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    args = parser.parse_args()
    verify(args.native.resolve(strict=True) if args.native else None)
