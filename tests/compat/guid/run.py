"""python -B tests/compat/guid/run.py [--runtime 10.0.10] from an x64 MSVC Developer prompt."""

import argparse
from collections import Counter
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
HEADER = Path("src/bcl/net10/guid.h")


def run(work, *command):
    result = subprocess.run(command, cwd=work, stdout=subprocess.PIPE, timeout=240)
    if result.returncode:
        sys.stderr.buffer.write(result.stdout)
        raise RuntimeError(f"{command[0]} exited {result.returncode}")
    return result.stdout


def check(work, runtime):
    revision = run(ROOT, "git", "rev-parse", "HEAD").decode().strip() if (ROOT / ".git").exists() else "snapshot"
    sources = [ROOT / HEADER, HERE / "guid_test.cpp", HERE / "Program.cs", HERE / "Reference.csproj"]
    digest = hashlib.sha256()
    for source in sources:
        dest = work / HEADER if source == ROOT / HEADER else work / source.name
        dest.parent.mkdir(parents=True, exist_ok=True)
        data = source.read_bytes()
        digest.update(data + b"\0")
        dest.write_bytes(data)
    sdk = run(work, "dotnet", "--version").decode().strip()
    if not sdk.startswith("10."):
        raise RuntimeError(f"Expected SDK 10, found {sdk}")
    print(f"base={revision} sources={digest.hexdigest()} SDK={sdk} MSVC={os.getenv('VCToolsVersion')}",
          flush=True)
    # A VS x64 prompt can inject Platform=x64 and change the default output path.
    run(work, "dotnet", "build", "Reference.csproj", "-c", "Release", "--disable-build-servers",
        "-p:NuGetAudit=false", "-v:q", "-o", "oracle")
    oracle = work / "oracle/Reference.dll"
    flags = ["exec", "--fx-version", runtime] if runtime else []
    result = run(work, "dotnet", *flags, oracle)
    (work / "oracle.txt").write_bytes(result)
    rows = result.splitlines()
    counts = Counter(row.split()[0].decode() for row in rows)
    if set(counts) != set("PEFVL") or len(rows) < 9000:
        raise RuntimeError("incomplete Guid oracle")
    print(f"reference={hashlib.sha256(result).hexdigest()} counts={dict(counts)}", flush=True)
    for mode, options in (("Debug", ("/Od", "/MDd")), ("Release", ("/O2", "/DNDEBUG", "/MD"))):
        run(work, "cl", "/nologo", "/std:c++17", "/W4", "/WX", "/EHsc", "/utf-8", *options,
            "/I", "src", "guid_test.cpp", f"/Fe{mode}.exe")
        output = run(work, work / f"{mode}.exe", "oracle.txt").decode().strip()
        if output != f"TASK-023 NovaCLR Guid rows={len(rows)} mismatches=0":
            raise RuntimeError(output)
        print(mode, output, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime", help="pin an installed Microsoft.NETCore.App 10.0.x patch")
    args = parser.parse_args()
    if args.runtime and not re.fullmatch(r"10\.0\.\d+", args.runtime):
        parser.error("expected 10.0.x")
    if os.getenv("VSCMD_ARG_TGT_ARCH") != "x64":
        parser.error("use x64 MSVC Developer PowerShell")
    work = Path(tempfile.mkdtemp(prefix="NovaCLR-guid-"))
    try:
        check(work, args.runtime)
    except (RuntimeError, OSError, subprocess.SubprocessError, ValueError) as error:
        sys.exit(f"Guid validation failed: {error}; retained {work}")
    shutil.rmtree(work)


if __name__ == "__main__":
    main()
