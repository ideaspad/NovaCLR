"""Replay generic numeric static accesses from a separate application assembly."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent


def run(work, *args):
    env = {k: v for k, v in os.environ.items() if k.casefold() != "platform"}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    return subprocess.run(args, cwd=work, env=env, check=True, stdout=subprocess.PIPE,
                          encoding="utf-8", timeout=180).stdout.strip()


def replay(work, native, checks):
    output = work / "bin/Oracle/release"
    store, client = output / "NarrowStore.dll", output / "NarrowClient.dll"
    rows = work / "rows.txt"
    if len(rows.read_text(encoding="utf-8").splitlines()) != 99:
        raise RuntimeError("incomplete Microsoft trace")
    result = run(work, native, store, client, rows)
    if result != "ImportedStatics contexts=2 rows=198 stale=1":
        raise RuntimeError(result)
    print("NovaCLR", result)
    threads = work / "threads.txt"
    if len(threads.read_text(encoding="utf-8").splitlines()) != 155:
        raise RuntimeError("incomplete Microsoft thread trace")
    result = run(work, checks, store, client, threads)
    expected = ("StaticImports signedness=4 readonly=2 tags=6 kinds=6 version=1 generation=2 storage=1 recovery=1 "
                "binding=1 limits=2 cached=2 threads=6 rows=155 phases=11")
    if result != expected:
        raise RuntimeError(result)
    print("NovaCLR", result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--checks", type=Path, required=True)
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="novaclr-static-imports-") as folder:
        work = Path(folder).resolve()
        sdk = run(work, "dotnet", "--version")
        if not sdk.startswith("10."):
            raise RuntimeError("requires .NET 10 SDK")
        run(work, "dotnet", "build", HERE / "Oracle.csproj", "-c", "Release", "--artifacts-path",
            work, "--nologo", "-m:1", "-p:NuGetAudit=false")
        trace = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
        (work / "rows.txt").write_text(trace + "\n", encoding="utf-8")
        threads = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll", "threads")
        (work / "threads.txt").write_text(threads + "\n", encoding="utf-8")
        print("Microsoft .NET 10.0.14 SDK", sdk, flush=True)
        replay(work, options.native.resolve(strict=True), options.checks.resolve(strict=True))
