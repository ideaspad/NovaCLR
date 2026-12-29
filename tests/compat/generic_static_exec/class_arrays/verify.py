"""Compare cross-image class array fields against independent .NET 10.0.14 traces."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def run(work, *args):
    env = {k: v for k, v in os.environ.items() if k.casefold() != "platform"}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    return subprocess.run(args, cwd=work, env=env, check=True, stdout=subprocess.PIPE,
                          encoding="utf-8", timeout=240).stdout.strip()


def reference(work, source):
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("requires .NET 10 SDK")
    config = work / "NuGet.Config"
    config.write_text("<configuration><packageSources><clear /></packageSources></configuration>",
                      encoding="utf-8")
    run(work, "dotnet", "build", source / "Oracle.csproj", "-c", "Release", "--artifacts-path",
        work, "--nologo", "-m:1", "-p:NuGetAudit=false", "-p:UseSharedCompilation=false",
        "-p:BuildInParallel=false", "--configfile", config)
    oracle = work / "bin/Oracle/release/Oracle.dll"
    trace = run(work, "dotnet", "--fx-version", "10.0.14", oracle)
    (work / "rows.txt").write_text(trace + "\n", encoding="utf-8")
    print("Microsoft .NET 10.0.14 SDK", sdk, flush=True)


def replay(work, native, checks):
    output = work / "bin/Oracle/release"
    store, client = output / "ReferenceStore.dll", output / "ReferenceClient.dll"
    trace = work / "rows.txt"
    if len(trace.read_text(encoding="utf-8").splitlines()) != 45:
        raise RuntimeError("incomplete Microsoft class array trace")
    result = run(work, native, store, client, trace)
    if result != "StaticClassArrays contexts=2 rows=90 stale=1":
        raise RuntimeError(result)
    print("NovaCLR", result, flush=True)
    result = run(work, checks, store, client)
    if result != "ClassArrays readonly=1 projection=2 recovery=1 rebuilt=1 mismatch=1":
        raise RuntimeError(result)
    print("NovaCLR", result, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--checks", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parent / "cases")
    parser.add_argument("--replay", type=Path, help="reuse a preserved .NET output directory")
    options = parser.parse_args()
    native = options.native.resolve(strict=True)
    checks = options.checks.resolve(strict=True)
    if options.replay:
        replay(options.replay.resolve(strict=True), native, checks)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-static-arrays-") as folder:
            work = Path(folder).resolve()
            reference(work, options.source.resolve(strict=True))
            replay(work, native, checks)
