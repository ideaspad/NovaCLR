"""Compare C# module initialization with .NET 10 and the public C11 host."""

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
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


def build(work, project, variant):
    output = work / variant
    run(work, "dotnet", "build", HERE / project, "-c", "Release", "--artifacts-path", output,
        "--nologo", "-p:NuGetAudit=false", f"-p:Broken={variant == 'broken'}")
    name = Path(project).stem
    return output / "bin" / name / "release" / f"{name}.dll"


def verify(work, host):
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise ValueError("requires .NET 10 SDK")
    healthy = build(work, "ModuleCases.csproj", "healthy")
    broken = build(work, "ModuleCases.csproj", "broken")
    oracle = build(work, "Oracle/Oracle.csproj", "oracle")
    summary = run(work, "dotnet", "--fx-version", "10.0.14", oracle, healthy, broken)
    if summary != "10.0.14 calls=19 rows=31 failures=6":
        raise ValueError(f"unexpected Microsoft reference {summary!r}")
    print("Microsoft SDK", sdk, "runtime", summary)
    print("healthy SHA256", hashlib.sha256(healthy.read_bytes()).hexdigest())
    print("broken SHA256", hashlib.sha256(broken.read_bytes()).hexdigest())
    trace = work / "modules.txt"
    print(trace.read_text(encoding="utf-8"), end="", flush=True)
    if host:
        actual = run(work, host.resolve(strict=True), healthy, broken, trace)
        if actual != "NovaCLR modules replays=2 calls=38 rows=62 failures=12":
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
        with tempfile.TemporaryDirectory(prefix="novaclr-modules-") as directory:
            verify(Path(directory).resolve(), args.native)
