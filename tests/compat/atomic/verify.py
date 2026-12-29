"""Run TASK-021 native concurrency and .NET 10 differential tests in isolation."""

import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]


def run(work, *command, data=None, expected=0):
    result = subprocess.run(command, cwd=work, input=data, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, timeout=180)
    if result.returncode != expected:
        sys.stderr.buffer.write(result.stdout[-2048:] + result.stderr[-2048:])
        raise ValueError(f"{Path(command[0]).name} returned {result.returncode}, expected {expected}")
    return result.stdout.decode("ascii", errors="replace").splitlines()


def build_native(work, compiler):
    source = HERE / "atomic_test.cpp"
    exe = work / "atomic_test.exe"
    if compiler == "msvc":
        run(work, "cl", "/nologo", "/std:c++17", "/EHsc", "/W4", "/WX", "/O2", "/DNDEBUG",
            "/utf-8", "/I", ROOT / "src", source, "/Fe:atomic_test.exe")
    else:
        run(work, compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-O2", "-DNDEBUG",
            "-pthread", "-I", ROOT / "src", source, "-o", exe)
    return exe


def verify(work, args):
    for name in ("Program.cs", "Reference.csproj"):
        shutil.copyfile(HERE / name, work / name)
    sdk = run(work, "dotnet", "--version")[-1]
    if not sdk.startswith("10."):
        raise ValueError("need .NET SDK 10")
    run(work, "dotnet", "build", "Reference.csproj", "-c", "Release", "--disable-build-servers",
        "-p:NuGetAudit=false", "-p:Platform=AnyCPU", "-o", "out")
    rows = run(work, "dotnet", "out/Reference.dll")
    if len(rows) != 6422 or any(len(row.split()) != 7 for row in rows):
        raise ValueError("incomplete Microsoft reference")
    print(f"Microsoft .NET SDK {sdk}, reference rows={len(rows)}", flush=True)
    exe = args.native.absolute() if args.native else build_native(work, args.compiler)
    # The native process sees only width, operation and three inputs.
    inputs = "".join(" ".join(row.split()[:5]) + "\n" for row in rows)
    actual = run(work, exe, "--vectors", data=inputs.encode("ascii"))
    if len(actual) != len(rows):
        raise ValueError(f"native row count {len(actual)}")
    for index, (wanted, observed) in enumerate(zip(rows, actual), 1):
        if wanted != observed:
            raise ValueError(f"row {index}: expected {wanted!r}, got {observed!r}")
    for invalid in (b"16 inc 0 0 0", b"32 add 2147483648 0 0", b"64 unknown 0 1 2",
                    b"32 atomic_read 1 2 3", b"64 cas 1 2", b""):
        run(work, exe, "--vectors", data=invalid, expected=2)
    print("native differential OK, malformed inputs rejected=6")
    for line in run(work, exe):
        print(line)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    choice = parser.add_mutually_exclusive_group()
    choice.add_argument("--native", type=Path)
    choice.add_argument("--compiler", choices=["msvc", "g++", "clang++"], default="msvc")
    with tempfile.TemporaryDirectory(prefix="novaclr-atomic-") as scratch:
        try:
            verify(Path(scratch), parser.parse_args())
        except (ValueError, OSError, subprocess.SubprocessError) as error:
            sys.exit(str(error))
