"""Run the Microsoft oracle alone or compare with the public C11 consumer."""

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent


def verify(native: Path | None):
    with tempfile.TemporaryDirectory(prefix="novaclr-boxing-") as folder:
        work = Path(folder)

        def run(*args):
            # Windows uppercases keys in os.environ. An inherited MSBuild
            # Platform=x64 would change the PE target and deterministic hash.
            env = {k: v for k, v in os.environ.items() if k.casefold() != "platform"}
            env["DOTNET_CLI_UI_LANGUAGE"] = "en"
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
        version, expected = run("dotnet", "--fx-version", "10.0.14", output / "Oracle.dll").splitlines()
        if version != "10.0.14":
            raise RuntimeError("Requires Microsoft .NET 10.0.14")
        dll = output / "Boxing.dll"
        digest = hashlib.sha256(dll.read_bytes()).hexdigest()
        print(f"Microsoft .NET {version} SDK {sdk} C# 14 Release {expected}", flush=True)
        print(f"Boxing.dll SHA256 {digest}", flush=True)
        if native:
            actual = run(native, dll, work / "rows.txt")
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
