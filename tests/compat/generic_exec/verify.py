"""Verify closed generic method calls on .NET 10 and the public C11 host."""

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


def verify(work, host):
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise ValueError("requires .NET 10 SDK")
    run(work, "dotnet", "build", HERE / "Oracle/Oracle.csproj", "-c", "Release",
        "--artifacts-path", work, "--nologo", "-p:NuGetAudit=false")
    output = work / "bin/Oracle/release"
    summary = run(work, "dotnet", "--fx-version", "10.0.14", output / "Oracle.dll")
    lines = summary.splitlines()
    if len(lines) != 11 or lines[-1] != "10.0.14 specs=6 cases=63 mixed=189":
        raise ValueError(f"unexpected reference version or count {summary!r}")
    print(summary)
    print("Microsoft .NET 10.0.14 SDK", sdk, "252 generic cases")
    inputs = []
    for dll, cases in (("GenericExec.dll", "generics.txt"), ("MixedExec.dll", "mixed.txt")):
        print(dll, "SHA256", hashlib.sha256((output / dll).read_bytes()).hexdigest())
        print((work / cases).read_text(encoding="utf-8"), end="", flush=True)
        inputs.extend([output / dll, work / cases])
    if host:
        actual = run(work, host.resolve(strict=True), *inputs)
        if actual.splitlines() != ["GenericCases methods=7/7 single=63 batch=7",
                                   "MixedCases methods=21/21 single=189 batch=21"]:
            raise ValueError(f"unexpected C host result {actual!r}")
        print(actual)
        print(run(work, host.resolve(strict=True), work / "bad-bound.dll"))
        print(run(work, host.resolve(strict=True), work / "bad-element.dll", "--element"))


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
        with tempfile.TemporaryDirectory(prefix="novaclr-generic-") as directory:
            verify(Path(directory).resolve(), args.native)
