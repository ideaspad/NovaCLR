"""Compare cross-image class references against independent .NET 10.0.14 traces."""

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
    for name, args in (("rows", ()), ("plain", ("plain",))):
        trace = run(work, "dotnet", "--fx-version", "10.0.14", oracle, *args)
        (work / (name + ".txt")).write_text(trace + "\n", encoding="utf-8")
    print("Microsoft .NET 10.0.14 SDK", sdk, flush=True)


def replay(work, native, checks, plain):
    output = work / "bin/Oracle/release"
    store, client = output / "ReferenceStore.dll", output / "ReferenceClient.dll"
    traces = [("rows", 44, (), "ClassReferenceStatics contexts=2 rows=88 stale=1 unsupported=2")]
    if plain:
        traces.append(("plain", 7, ("plain",), "PlainClassStatics contexts=2 rows=14 stale=1"))
    for name, count, args, expected in traces:
        trace = work / (name + ".txt")
        if len(trace.read_text(encoding="utf-8").splitlines()) != count:
            raise RuntimeError("incomplete Microsoft trace " + name)
        result = run(work, native, store, client, *args, trace)
        if result != expected:
            raise RuntimeError(result)
        print("NovaCLR", result, flush=True)
    result = run(work, checks, store, client)
    if result != "StaticClass readonly=1 tags=1 kinds=1 roots=1 binding=2 member=1 recovery=1 rebuilt=2":
        raise RuntimeError(result)
    print("NovaCLR", result, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", action="store_true", help="also exercise direct TypeRef owners")
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--checks", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parent / "cases")
    parser.add_argument("--replay", type=Path, help="reuse a preserved .NET output directory")
    options = parser.parse_args()
    native = options.native.resolve(strict=True)
    checks = options.checks.resolve(strict=True)
    if options.replay:
        replay(options.replay.resolve(strict=True), native, checks, options.plain)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-static-classes-") as folder:
            work = Path(folder).resolve()
            reference(work, options.source.resolve(strict=True))
            replay(work, native, checks, options.plain)
