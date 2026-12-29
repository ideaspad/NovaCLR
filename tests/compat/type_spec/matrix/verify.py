"""Build the mutable CLI matrix fixture and compare its public NovaCLR calls."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent


def adjusted(image):
    # Find whole Roslyn array #Blob entries, including their 1-byte length.
    # Body fields are rank, sizes count/values and lower-bound count/values.
    for element, rank, body in (
        ("08", 2, "02 01 09 01 7b"),        # Int32[,], first length 9 and lower bound -3
        ("11 08", 2, "02 00 02 7f 04"),     # Cell, lower bounds -1, +2
        ("0a", 3, "03 00 03 00 02 7d"),     # Int64, lower bounds 0, +1, -2
        ("0b", 2, "02 02 01 02 00"),        # UInt64, lengths 1 and 2
        ("0e", 4, "02 02 05 03 02 7f 04"),  # String[,], both lengths and lower bounds
        ("09", 3, "01 01 07 01 bf 7f"),     # UInt32[*], signed two-byte -65
        ("08", 5, "01 01 05 01 df ff bf ff"),  # Int32[*], signed four-byte -8193
        ("05", 4, "20 00 00"),              # Byte, CLI rank 32, no explicit bounds
    ):
        head = bytes.fromhex("14 " + element)
        old = head + bytes((rank, 0, rank)) + bytes(rank)
        new = head + bytes.fromhex(body)
        pattern = bytes([len(old)]) + old
        if image.count(pattern) != 1 or len(new) > len(old):
            raise ValueError("inspect array TypeSpec " + pattern.hex())
        image = image.replace(pattern, bytes([len(new)]) + new + bytes(len(old) - len(new)))
    return image


def run(work, native):
    for name in ("Program.cs", "MatrixSpec.csproj"):
        shutil.copyfile(HERE / name, work / name)
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env, text=True, timeout=30).strip()
    if not sdk.startswith("10.0."):
        raise RuntimeError("requires .NET 10 SDK")
    subprocess.run(["dotnet", "build", "MatrixSpec.csproj", "-c", "Release", "-p:NuGetAudit=false",
                    "-m:1", "--disable-build-servers", "-v:q"], cwd=work, env=env, check=True, timeout=240)
    sample = work / "bin/Release/net10.0/MatrixSpec.dll"
    sample.write_bytes(adjusted(sample.read_bytes()))
    print("SDK", sdk, "MatrixSpec.dll SHA-256", hashlib.sha256(sample.read_bytes()).hexdigest(), flush=True)
    rows = work / "expected.txt"
    output = subprocess.check_output(["dotnet", sample], cwd=work, env=env, timeout=60)
    rows.write_bytes(output)
    if len(output.splitlines()) != 9:
        raise RuntimeError("expected nine matrix reference rows")
    for row in output.splitlines():
        # A failed condition in a reflection probe returns a constant error.
        fields = row.split()
        if len(fields) != 15 or len(set(fields[2::2])) == 1:
            raise RuntimeError("unexpected reference result " + row.decode("ascii"))
    if native:
        subprocess.run([native.resolve(), sample, rows], cwd=work, check=True, timeout=90)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    work = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="matrix-spec-")).resolve()
    if args.output:
        work.mkdir()
    try:
        run(work, args.native)
    except BaseException:
        print("Retained failed fixture", work, flush=True)
        raise
    if not args.output:
        if work.parent != Path(tempfile.gettempdir()).resolve() or work.is_symlink():
            raise RuntimeError("temporary fixture location changed")
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
