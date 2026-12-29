"""Generate .NET 10 reference rows, then run the C11 struct array differential."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent


def run(work, native, frames=None):
    (work / "reference").mkdir()
    for source in ("StructArray.cs", "StructArray.csproj", "reference/Program.cs",
                   "reference/Reference.csproj"):
        shutil.copyfile(HERE / source, work / source)
    env = {key: value for key, value in os.environ.items() if key.upper() not in {"PLATFORM", "LIB"}}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env,
                                  text=True, timeout=30).strip()
    if not sdk.startswith("10."):
        raise RuntimeError("Requires .NET 10 SDK")
    print("SDK", sdk, flush=True)
    subprocess.run(["dotnet", "build", "reference/Reference.csproj", "-c", "Release",
                    "-m:1", "-p:NuGetAudit=false", "--disable-build-servers", "-v:q"],
                   cwd=work, env=env, check=True, timeout=180)
    binaries = work / "reference/bin/Release/net10.0"
    sample = binaries / "StructArray.dll"
    # The CLI lower-bound constructor takes two I4 arguments per dimension.
    # C# emits length-only constructors. Reduce each synthetic TypeSpec's rank
    # without moving tokens or offsets. Reference checks the resolved targets.
    def shape(rank, element):
        # Blob length, ARRAY, element, rank, zero sizes, rank zero lower bounds.
        return (bytes((rank + 4 + len(element), 0x14)) + element +
                bytes((rank, 0, rank)) + bytes(rank))

    image = sample.read_bytes()
    # Find the sole rank-four VALUETYPE TypeSpec with a one-byte local
    # TypeDefOrRefEncoded. The reference also resolves the Payload constructor.
    candidates = [bytes((0x11, row << 2)) for row in range(1, 32)
                  if shape(4, bytes((0x11, row << 2))) in image]
    if len(candidates) != 1:
        raise ValueError("expected one rank-four struct element type")
    for rank, element in ((2, bytes([8])), (3, bytes([8])), (2, candidates[0]),
                          (2, bytes([10])), (2, bytes([11]))):
        original = shape(2 * rank, element)
        if image.count(original) != 1:
            raise ValueError(f"expected a unique rank-{2 * rank} TypeSpec for {element.hex()}")
        image = image.replace(original, shape(rank, element) + bytes(rank))
    sample.write_bytes(image)
    rows = work / "expected.txt"
    subprocess.run(["dotnet", binaries / "Reference.dll", rows], cwd=work, env=env,
                   check=True, timeout=45)
    for path in (sample, rows):
        print(path.name, hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)
    if frames:
        subprocess.run([frames.resolve(), sample], cwd=work, check=True, timeout=60)
    if native:
        subprocess.run([native.resolve(), sample, rows], cwd=work, check=True, timeout=90)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path, help="retain files in a new directory")
    parser.add_argument("--frames", type=Path, help="inspect wide array borrows in verified frame maps")
    args = parser.parse_args()
    if args.frames and not args.native:
        parser.error("--frames requires --native")
    if args.output:
        work = args.output.resolve()
        work.mkdir()
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-struct-array-")).resolve()
    try:
        run(work, args.native, args.frames)
    except BaseException:
        print("Retained failed inputs:", work, file=sys.stderr)
        raise
    if not args.output:
        if work.parent != Path(tempfile.gettempdir()).resolve() or work.is_symlink():
            raise RuntimeError("Temporary directory changed")
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
