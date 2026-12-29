"""Compare stack-only typed references with a separate Microsoft .NET 10 process."""

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent


def run(work: Path, *args) -> str:
    env = {k: v for k, v in os.environ.items() if k.casefold() != "platform"}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    result = subprocess.run(args, cwd=work, timeout=180, env=env, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
    if result.returncode:
        raise RuntimeError(f"{Path(args[0]).name} exited {result.returncode}\n{result.stdout}")
    return result.stdout.strip()


def prepare(work: Path) -> tuple[Path, Path, str]:
    work = work.resolve()
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("Requires SDK 10")
    run(work, "dotnet", "build", HERE / "Oracle/Oracle.csproj", "-c", "Release",
        "--artifacts-path", work, "--nologo", "-p:NuGetAudit=false", "-m:2")
    output = work / "bin/Oracle/release"
    version, expected = run(work, "dotnet", "--fx-version", "10.0.14", output / "Oracle.dll").splitlines()
    if version != "10.0.14":
        raise RuntimeError("Requires Microsoft .NET 10.0.14")
    dll = work / "TypedRefs.dll"
    print(f"Microsoft .NET {version} SDK {sdk} C# 14 Release {expected}", flush=True)
    print("TypedRefs.dll SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    return dll, work / "rows.txt", expected


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="novaclr-typedref-") as folder:
        work = Path(folder)
        dll, rows, expected = prepare(work)
        if args.native:
            actual = run(work, args.native.resolve(strict=True), dll, rows)
            if actual != expected:
                raise RuntimeError(f"Expected {expected}, NovaCLR returned {actual}")
            print(f"NovaCLR C11 {actual} OK")
