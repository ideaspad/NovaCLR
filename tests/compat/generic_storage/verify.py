"""Compare closed generic storage boundaries with the same DLL on Microsoft .NET 10."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
REFERENCE = "10.0.14"


def run(work, *args):
    env = {k: v for k, v in os.environ.items() if k.casefold() != "platform"}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    result = subprocess.run(args, cwd=work, timeout=150, env=env, encoding="utf-8",
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, errors="replace")
    if result.returncode:
        raise RuntimeError(f"{Path(args[0]).name} exited {result.returncode}\n{result.stdout}")
    return result.stdout.strip()


def verify(work, native):
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("requires the .NET 10 SDK")
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "-c", "Release",
        "--artifacts-path", work, "--nologo", "-m:1")
    oracle = work / "bin/Oracle/release/Oracle.dll"
    rejected = []
    if native:
        for mode in ("assembly", "key", "version", "flags", "culture", "namespace", "parent"):
            dest = work / "rejected" / mode
            dest.mkdir(parents=True)
            summary = run(dest, "dotnet", "--fx-version", REFERENCE, oracle, mode)
            if summary != f"generated {mode}":
                raise RuntimeError(f"unexpected identity fixture {summary!r}")
            rejected.append(dest / "Storage.dll")

    for mode in ("facade", "corelib"):
        dest = work if mode == "facade" else work / "corelib"
        dest.mkdir(exist_ok=True)
        result = run(dest, "dotnet", "--fx-version", REFERENCE, oracle, mode)
        dll = dest / "Storage.dll"
        cases = dest / "cases.txt"
        data = [line.split() for line in cases.read_text(encoding="utf-8").splitlines()]
        if (result != f"{REFERENCE} methods=50 inputs=15" or len(data) != 50
                or any(len(row) != 31 for row in data) or len({row[0] for row in data}) != 50):
            raise RuntimeError(f"unexpected reference version or sample count {result!r}")
        if mode == "corelib" and cases.read_bytes() != (work / "cases.txt").read_bytes():
            raise RuntimeError("reference values differ between the two owner scopes")
        print("Microsoft .NET", result, "SDK", sdk, mode,
              "DLL SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
        if native:
            controls = rejected if mode == "corelib" else []
            actual = run(dest, native.resolve(strict=True), dll, cases, *controls)
            print(actual, flush=True)
            expected = ["StorageCases methods=50/50 single=750 batch=50"]
            if controls:
                expected.append("Rejected owners=7 recovery=1")
            if actual.splitlines() != expected:
                raise RuntimeError("unexpected host count")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--output", type=Path, help="retain files in a new directory")
    options = parser.parse_args()
    if options.output:
        options.output.mkdir(parents=True)
        verify(options.output.resolve(), options.native)
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-storage-")).resolve()
        try:
            verify(work, options.native)
        except BaseException:
            print("Retained failed inputs:", work, file=sys.stderr)
            raise
        if work.parent != Path(tempfile.gettempdir()).resolve() or work.is_symlink():
            raise RuntimeError("Temporary directory changed")
        shutil.rmtree(work)
