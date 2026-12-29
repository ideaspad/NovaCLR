"""Run stack and block instructions in the same DLL on .NET and NovaCLR."""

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


def verify(work, host):
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise ValueError("requires .NET 10 SDK")
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "-c", "Release",
        "--artifacts-path", work, "--nologo", "-m:1", "-p:NuGetAudit=false")
    output = work / "bin/Oracle/release"
    dll = work / "BlockExec.dll"
    summary = run(work, "dotnet", "--fx-version", "10.0.14", output / "Oracle.dll")
    if summary.splitlines()[10:11] != ["10.0.14 10"] or len(summary.splitlines()) != 17:
        raise ValueError(f"unexpected reference version or count {summary!r}")
    print(summary)
    print("Microsoft .NET 10.0.14 SDK", sdk, "50 block cases, DLL SHA256",
          hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    cases = work / "blocks.txt"
    print(cases.read_text(encoding="utf-8"), end="", flush=True)
    probe = output / "StackProbe.dll"
    stack = work / "stack.txt"
    print("30 Roslyn stackalloc cases, DLL SHA256", hashlib.sha256(probe.read_bytes()).hexdigest())
    print(stack.read_text(encoding="utf-8"), end="", flush=True)
    if host:
        actual = run(work, host.resolve(strict=True), dll, cases, probe, stack)
        if actual.splitlines() != ["NovaCLR blocks methods=10/10 single=50 batch=10",
                                  "NovaCLR stackalloc methods=6/6 single=30 batch=6"]:
            raise ValueError(f"unexpected C host result {actual!r}")
        print(actual)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--output", type=Path, help="retain files in a new directory")
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.native)
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-blocks-")).resolve()
        try:
            verify(work, args.native)
        except BaseException:
            print("Retained failed inputs:", work, file=sys.stderr)
            raise
        if work.parent != Path(tempfile.gettempdir()).resolve() or work.is_symlink():
            raise RuntimeError("Temporary directory changed")
        shutil.rmtree(work)
