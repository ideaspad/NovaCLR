"""Build the Task 016 oracle in isolation, then exercise the public C11 consumer."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
TOKENS = {"System.Runtime": "b03f5f7f11d50a3a", "System.Memory": "cc7b13ffcd2ddd51"}


def prepare(work):
    (work / "reference").mkdir()
    for name in ("Probe.cs", "IntrinsicProbe.csproj", "reference/Reference.csproj",
                 "reference/Program.cs"):
        shutil.copyfile(HERE / name, work / name)
    env = {key: value for key, value in os.environ.items() if key.upper() not in {"PLATFORM", "LIB"}}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env,
                                  text=True, timeout=30).strip()
    if not sdk.startswith("10."):
        raise RuntimeError("Requires .NET 10 SDK")
    print("SDK", sdk, flush=True)
    subprocess.run(["dotnet", "build", "reference/Reference.csproj", "-c", "Release",
                    "-p:NuGetAudit=false", "--disable-build-servers", "-v:q"],
                   cwd=work, env=env, check=True, timeout=180)
    binaries = work / "reference/bin/Release/net10.0"
    rows = work / "expected.txt"
    subprocess.run(["dotnet", binaries / "Reference.dll", rows], cwd=work, env=env,
                   check=True, timeout=45)
    original = binaries / "IntrinsicProbe.dll"
    image = original.read_bytes()
    variants = []
    for scope, token in TOKENS.items():
        # The oracle checks both keys and scopes independently through PEReader.
        # This DLL must have just one occurrence of each length-prefixed key.
        blob = bytes.fromhex("08" + token)
        if image.count(blob) != 1:
            raise ValueError(f"Review {scope} token location")
        changed = bytearray(image)
        changed[image.index(blob) + 1] ^= 1
        path = work / f"wrong-{scope}.dll"
        path.write_bytes(changed)
        variants.append(path)
    for path in (original, rows, *variants):
        print(path.name, hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)
    return original, rows, *variants


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path, help="retain files in a new directory")
    args = parser.parse_args()
    if args.output:
        work = args.output.resolve()
        work.mkdir()
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-intrinsics-")).resolve()
    try:
        inputs = prepare(work)
        if args.native:
            runtime = Path(shutil.which("dotnet")).resolve().parent / "shared/Microsoft.NETCore.App/10.0.14"
            subprocess.run([args.native.resolve(), *inputs, runtime / "System.Runtime.dll",
                            runtime / "System.Private.CoreLib.dll"], cwd=work, check=True, timeout=90)
    except BaseException:
        print("Retained failed inputs:", work, file=sys.stderr)
        raise
    if not args.output:
        if work.parent != Path(tempfile.gettempdir()).resolve() or work.is_symlink():
            raise RuntimeError("Temporary directory changed")
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
