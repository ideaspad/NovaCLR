"""Compare cross-image nested class initializers against independent .NET 10.0.14 traces."""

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
    for name, args in (("rows", ()), ("fault", ("failed",))):
        trace = run(work, "dotnet", "--fx-version", "10.0.14", oracle, *args)
        (work / (name + ".txt")).write_text(trace + "\n", encoding="utf-8")
    print("Microsoft .NET 10.0.14 SDK", sdk, flush=True)


def replay(work, native, checks):
    output = work / "bin/Oracle/release"
    store, client = output / "ReferenceStore.dll", output / "ReferenceClient.dll"
    traces = (("rows", 33, (), "StaticClassInitializers"), ("fault", 9, ("failed",), "FailedModule"))
    for name, count, args, kind in traces:
        trace = work / (name + ".txt")
        rows = trace.read_text(encoding="utf-8").splitlines()
        if len(rows) != count or (args and rows.count("1 Read 0 6 111111") != 2):
            raise RuntimeError("incomplete Microsoft initializer trace " + name)
        result = run(work, native, store, client, trace, *args)
        if result != f"{kind} contexts=2 rows={2 * count} stale=1":
            raise RuntimeError(result)
        print("NovaCLR", result, flush=True)
    result = run(work, checks, store, client)
    if result != "ClassInitializers preflight=1 module=1 rebuilt=1 nested=2 isolated=1":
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
        with tempfile.TemporaryDirectory(prefix="novaclr-static-init-") as folder:
            work = Path(folder).resolve()
            reference(work, options.source.resolve(strict=True))
            replay(work, native, checks)
