"""Build the C# 14 fixture and compare its .NET results with the public host."""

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
    result = subprocess.run(args, cwd=work, timeout=150, env=env, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
    if result.returncode:
        raise RuntimeError(f"{Path(args[0]).name} exited {result.returncode}\n{result.stdout}")
    return result.stdout.strip()


def prepare(work: Path, basic: bool = False, *, group: str = "full") -> tuple[Path, Path, str]:
    work = work.resolve()
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("Requires SDK 10")
    run(work, "dotnet", "build", HERE / "Oracle/Oracle.csproj", "-c", "Release",
        "--artifacts-path", work, "--nologo", "-p:NuGetAudit=false")
    output = work / "bin/Oracle/release"
    version, expected = run(work, "dotnet", "--fx-version", "10.0.14", output / "Oracle.dll",
                            "basic" if basic else group).splitlines()
    if version != "10.0.14":
        raise RuntimeError("Requires Microsoft .NET 10.0.14")
    dll = output / "StructExec.dll"
    print(f"Microsoft .NET {version} SDK {sdk} C# 14 Release {expected}", flush=True)
    print("StructExec.dll SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    return dll, work / "rows.txt", expected


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument("--basic", action="store_true")
    selection.add_argument("--group", choices=("basic", "combined", "nested", "aliases", "full"),
                           default="full")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="novaclr-struct-") as folder:
        work = Path(folder)
        dll, rows, expected = prepare(work, args.basic, group=args.group)
        if args.native:
            actual = run(work, args.native.resolve(strict=True), dll, rows)
            if actual != expected:
                raise RuntimeError(f"Expected {expected}, NovaCLR returned {actual}")
            print(f"NovaCLR C11 scalar+batch {actual} OK")
