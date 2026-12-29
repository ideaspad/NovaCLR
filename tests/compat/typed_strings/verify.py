"""Build an isolated .NET 10 string oracle and compare an independent C11 consumer."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent


def prepare(work):
    for folder in ("fixture", "reference"):
        (work / folder).mkdir()
        for path in (HERE / folder).iterdir():
            if path.suffix in (".cs", ".csproj"):
                shutil.copyfile(path, work / folder / path.name)
    env = {key: value for key, value in os.environ.items() if key.upper() not in {"PLATFORM", "LIB"}}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env,
                                  text=True, timeout=30).strip()
    if not sdk.startswith("10."):
        raise RuntimeError("need .NET 10 SDK")
    print("SDK", sdk, flush=True)
    subprocess.run(["dotnet", "build", "reference/Reference.csproj", "-c", "Release",
                    "--disable-build-servers", "-p:NuGetAudit=false", "-p:Platform=AnyCPU", "-v:q"],
                   cwd=work, env=env, check=True, timeout=180)
    binaries = work / "reference/bin/Release/net10.0"
    alternate = work / "duplicate"
    shutil.copytree(binaries, alternate)
    # Two separate #US indexes now name equal payloads. Keep the byte count,
    # flag, metadata offsets and method bodies intact.
    other = alternate / "StringCases.dll"
    image = other.read_bytes()
    before = b"\x07" + "A\0C".encode("utf-16le")
    after = b"\x07" + "A\0B".encode("utf-16le")
    if image.count(before) != 1 or image.count(after) != 1:
        raise ValueError("ambiguous UTF-16 literal")
    other.write_bytes(image.replace(before, after))
    # Keep the call signatures and type names. A fabricated System.Runtime
    # assembly identity must not receive built-in string behavior.
    key = bytes.fromhex("08B03F5F7F11D50A3A")
    if image.count(key) != 1:
        raise ValueError("ambiguous System.Runtime public key token")
    wrong = bytearray(image)
    wrong[image.index(key) + 1] ^= 1
    forged = work / "wrong-scope.dll"
    forged.write_bytes(wrong)
    inputs = []
    for folder, mode in ((binaries, "original"), (alternate, "duplicate")):
        rows = work / f"{mode}.txt"
        subprocess.run(["dotnet", folder / "Reference.dll", rows, mode], cwd=work, env=env,
                       check=True, timeout=45)
        fixture = folder / "StringCases.dll"
        for path in (fixture, rows):
            print(mode, path.name, hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)
        inputs.append((fixture, rows))
    return inputs, forged


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.output:
        work = args.output.resolve()
        work.mkdir()
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-string-")).resolve()
    try:
        inputs, forged = prepare(work)
        if args.native:
            for fixture, rows in inputs:
                subprocess.run([args.native.resolve(), fixture, rows], cwd=work, check=True, timeout=90)
            subprocess.run([args.native.resolve(), forged, "--wrong-scope"],
                           cwd=work, check=True, timeout=90)
    except BaseException:
        print("Retained failed inputs:", work, file=sys.stderr)
        raise
    if not args.output:
        if work.parent != Path(tempfile.gettempdir()).resolve() or work.is_symlink():
            raise RuntimeError("Temporary directory changed")
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
