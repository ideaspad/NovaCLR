"""Compare persistent fields on closed generic types in .NET 10 and the public C11 host."""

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


def verify(work, host, threads=None):
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise ValueError("requires .NET 10 SDK")
    run(work, "dotnet", "build", HERE / "Oracle/Oracle.csproj", "-c", "Release",
        "--artifacts-path", work, "--nologo", "-m:1", "-p:NuGetAudit=false")
    output = work / "bin/Oracle/release"
    dll = output / "StaticExec.dll"
    summary = run(work, "dotnet", "--fx-version", "10.0.14", output / "Oracle.dll")
    lines = summary.splitlines()
    if len(lines) != 2 or lines[0] != "10.0.14":
        raise ValueError(f"unexpected reference summary {summary!r}")
    expected = lines[1]
    cases = work / "statics.txt"
    print("Microsoft .NET 10.0.14 SDK", sdk, expected, flush=True)
    print("StaticExec.dll SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    if host:
        actual = run(work, host.resolve(strict=True), dll, cases, work / "readonly.dll", work / "mismatch.dll")
        if actual != expected:
            raise ValueError(f"expected {expected!r} got {actual!r}")
        print(actual)
    if threads:
        result = run(work, threads.resolve(strict=True), dll, work / "threads.txt", work / "lifetimes.txt")
        if result.splitlines() != [
            "ThreadStatics methods=12 states=2 threads_per_state=99 rows_per_state=1003 budget_refusals=4",
            "StaticReferences phases=10 rows=37 workers=4 faults=1 owners=2 wrong_thread_refusals=8",
        ]:
            raise ValueError(f"unexpected thread replay summary {result!r}")
        print(result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--threads", type=Path, help="internal serialized thread replay host")
    parser.add_argument("--output", type=Path, help="retain files in a new directory")
    args = parser.parse_args()
    if args.threads and not args.native:
        parser.error("--threads requires --native")
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.native, args.threads)
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-generic-static-")).resolve()
        try:
            verify(work, args.native, args.threads)
        except BaseException:
            print("Retained failed inputs:", work, file=sys.stderr)
            raise
        if work.parent != Path(tempfile.gettempdir()).resolve() or work.is_symlink():
            raise RuntimeError("Temporary directory changed")
        shutil.rmtree(work)
