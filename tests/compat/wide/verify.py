"""Run the .NET 10.0.10 integer oracle and compare to the standalone C++ helper."""

import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
VECTORS = "36b0966e13c6459d3ca3aff79455b8c81d9cd8d170ff188a79e70e0e39e773f9"


def run(work, *args, reject=False):
    command = subprocess.run(args, cwd=work, timeout=120, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
    if command.returncode != (1 if reject else 0):
        raise RuntimeError(f"{args[0]} exited {command.returncode}\n{command.stdout}")
    return command.stdout.strip()


def verify(work, native):
    for name in ("Wide.csproj", "Wide.cs"):
        shutil.copyfile(HERE / name, work / name)
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise ValueError("requires .NET SDK 10")
    run(work, "dotnet", "build", "-c", "Release", "--nologo", "-p:Platform=AnyCPU")
    dll = work / "bin/Release/net10.0/Wide.dll"
    vectors = work / "wide.bin"
    # Only .NET supplies the expected rows. Run the consumer before checking
    # the frozen digest so a behavioral change reports its first mismatch.
    summary = run(work, "dotnet", "--fx-version", "10.0.10", dll, vectors)
    if summary != "10.0.10 43 156318":
        raise ValueError(f"Unexpected runtime, boundary count or row count: {summary}")
    data = bytearray(vectors.read_bytes())
    print("SDK", sdk, "runtime/edges/records", summary)
    print("Wide.dll SHA-256", hashlib.sha256(dll.read_bytes()).hexdigest())
    print(run(work, native, vectors))
    if len(data) != 30 * 156318 or hashlib.sha256(data).hexdigest() != VECTORS:
        raise ValueError("Unexpected .NET vector digest or length")
    invalid = work / "altered.bin"
    data[22] ^= 1
    invalid.write_bytes(data)
    message = run(work, native, invalid, reject=True)
    if "record 0 IL=0058" not in message:
        raise ValueError(f"Missing first mismatch: {message}")
    invalid.write_bytes(data[:22])
    run(work, native, invalid, reject=True)
    print("Altered result and truncated input both rejected")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    args = parser.parse_args()
    work = Path(tempfile.mkdtemp(prefix="novaclr-wide-"))
    try:
        verify(work, args.native.resolve(strict=True))
    except BaseException:
        print("Failed input retained at", work)
        raise
    shutil.rmtree(work)


if __name__ == "__main__":
    main()
