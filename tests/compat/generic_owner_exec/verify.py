"""Compare static calls on closed generic types in .NET 10 and the public C11 host."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent


def run(work, *args):
    env = {k: v for k, v in os.environ.items() if k.casefold() != "platform"}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    result = subprocess.run(args, cwd=work, timeout=150, env=env, encoding="utf-8",
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, errors="replace")
    if result.returncode:
        raise RuntimeError(f"{Path(args[0]).name} exited {result.returncode}\n{result.stdout}")
    return result.stdout.strip()


def verify(work, host, frames=None):
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise ValueError("requires .NET 10 SDK")
    run(work, "dotnet", "build", HERE / "Oracle/Oracle.csproj", "-c", "Release",
        "--artifacts-path", work, "--nologo", "-m:1", "-p:NuGetAudit=false")
    output = work / "bin/Oracle/release"
    dll = output / "OwnerExec.dll"
    summary = run(work, "dotnet", "--fx-version", "10.0.14", output / "Oracle.dll")
    lines = summary.splitlines()
    if len(lines) != 24 or lines[-1] != "10.0.14 samples=243":
        raise ValueError(f"unexpected reference version or count {summary!r}")
    print(summary)
    print("Microsoft .NET 10.0.14 SDK", sdk, "243 owner cases, DLL SHA256",
          hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    cases = work / "owners.txt"
    print(cases.read_text(encoding="utf-8"), end="", flush=True)
    if host:
        actual = run(work, host.resolve(strict=True), dll, cases)
        if actual != "OwnerCases methods=27/27 single=243 batch=27":
            raise ValueError(f"unexpected C host result {actual!r}")
        print(actual)
    if frames:
        actual = run(work, frames.resolve(strict=True), dll)
        if actual != "OwnerFrames bindings=5 declarations=24 siblings=3 initobj=2 public=2 recovery=ok":
            raise ValueError(f"unexpected frame test result {actual!r}")
        print(actual)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--frames", type=Path, help="check the native frame maps and rejection paths")
    parser.add_argument("--output", type=Path, help="retain files in a new directory")
    args = parser.parse_args()
    if args.frames and not args.native:
        parser.error("--frames requires --native")
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.native, args.frames)
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-owner-")).resolve()
        try:
            verify(work, args.native, args.frames)
        except BaseException:
            print("Retained failed inputs:", work, file=sys.stderr)
            raise
        if work.parent != Path(tempfile.gettempdir()).resolve() or work.is_symlink():
            raise RuntimeError("Temporary directory changed")
        shutil.rmtree(work)
