"""Compare mixed-field overlap and reachability with .NET 10 Span<T>.CopyTo."""

import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile

from verify import HERE, run


def verify_field_copies(work, native):
    for name in ("Reference.csproj", "FieldCopies.cs"):
        shutil.copyfile(HERE / name, work / name)
    sdk, = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("requires .NET 10 SDK")
    run(work, "dotnet", "build", "Reference.csproj", "-c", "Release", "--nologo",
        "-m:1", "-p:DefineConstants=GC_FIELD_COPIES", "-p:NuGetAudit=false")
    dll = work / "bin/Release/net10.0/Reference.dll"
    expected = run(work, "dotnet", "--fx-version", "10.0.14", dll)
    actual = run(work, native)
    # All pairs of valid start positions for each length in [0, 5].
    size = 2 * sum((6 - count) ** 2 for count in range(6))
    modes = ("full", "incremental", "fallback")
    if len(expected) != size or len(actual) != len(modes) * size:
        raise ValueError(f"unexpected row counts: {len(expected)} and {len(actual)}")
    if set(expected[1::2]) != {"0" * 10}:
        raise ValueError("managed cycle survived frame exit")
    for index, mode in enumerate(modes):
        rows = actual[index * size:(index + 1) * size]
        for i, (left, right) in enumerate(zip(expected, rows, strict=True), 1):
            if left != right:
                raise ValueError(f"{mode} row {i}: expected {left!r}, got {right!r}")
    print("SDK", sdk, "Microsoft.NETCore.App 10.0.14",
          "FieldCopies SHA-256", hashlib.sha256(dll.read_bytes()).hexdigest())
    print("TEST-026/027/035 mixed field copies: 91 ranges, 182 observations per mode")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    args = parser.parse_args()
    directory = Path(tempfile.mkdtemp(prefix="novaclr-field-copies-"))
    try:
        verify_field_copies(directory, args.native.resolve(strict=True))
    except BaseException:
        print("Failure retained at", directory)
        raise
    shutil.rmtree(directory)
