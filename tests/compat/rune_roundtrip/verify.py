"""Generate the .NET oracle and test NovaCLR's bound Rune operations in a separate process."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def run(work, *args):
    env = {key: value for key, value in os.environ.items() if key.upper() not in {"PLATFORM", "LIB"}}
    env["DOTNET_PROCESSOR_COUNT"] = "1"
    process = subprocess.run(args, cwd=work, env=env, timeout=180, capture_output=True)
    if process.returncode:
        sys.stderr.buffer.write(process.stderr)
        sys.stderr.buffer.write(process.stdout)
        raise RuntimeError(f"{args[0]} returned {process.returncode}")
    return process.stdout.decode("utf-8").strip()


def verify(work, native):
    project = Path(__file__).resolve().with_name("Oracle.csproj")
    run(work, "dotnet", "build", project, "-c", "Release", "-m:1", "--nologo",
        "--artifacts-path", work, "-p:NuGetAudit=false")
    dll = work / "bin/Oracle/release/Oracle.dll"
    oracle = run(work, "dotnet", "--fx-version", "10.0.14", dll)
    print(oracle, flush=True)
    if oracle != "Microsoft.NETCore.App 10.0.14 sequences=200000 scalars=1112064":
        raise ValueError("incomplete reference")
    data = work / "reference.bin"
    print("reference SHA256", hashlib.sha256(data.read_bytes()).hexdigest(), flush=True)
    result = run(work, native, dll, data)
    print(result)
    if result != "NovaCLR Rune decodes=400000 scalars=1112064 short=1112064":
        raise ValueError("incomplete native comparison")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    options = parser.parse_args()
    if options.output:
        folder = options.output.resolve()
        folder.mkdir(parents=True)
    else:
        folder = Path(tempfile.mkdtemp(prefix="nclr-rune-")).resolve()
    try:
        verify(folder, options.native.resolve(strict=True))
    except BaseException:
        print("Retained inputs:", folder, file=sys.stderr)
        raise
    if not options.output:
        shutil.rmtree(folder)
