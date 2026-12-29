"""Compare direct VM UTF-16 operations against Microsoft .NET 10.0.10."""

import argparse
import hashlib
from pathlib import Path
import random
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent


def cases():
    # Raw code units travel as ASCII hex so no text codec can repair a surrogate.
    values = ["-", ".", "0000", "00000061", "0041", "0061", "00610000",
              "006100000061", "00610062", "006100620061", "0061006200610062",
              "D800", "DC00", "D83DDE00", "D83D", "DE00", "DC00D800", "FFFF",
              "00E9", "00650301", "004100004E2DD83DDE000042", "4E2D"]
    for left in values:
        n = len(left) // 4
        bounds = [-2147483648, -1, 0, 1, n - 1, n, n + 1, 2147483647]
        yield f"length {left} - 0 0"
        for start in sorted(set(bounds)):
            for op in ("at", "tail"):
                yield f"{op} {left} - {start} 0"
            for count in sorted(set(bounds)):
                yield f"sub {left} - {start} {count}"
        for right in values:
            for op in ("compare", "equals", "concat", "contains"):
                yield f"{op} {left} {right} 0 0"
            for start, count in [(0, n), (n, 0), (1, n - 1), (-1, 0), (n, 1),
                                 (0, -1), (1, 2147483647), (-2147483648, 0)]:
                yield f"find {left} {right} {start} {count}"
    for n in range(65):
        prefix = "007A" * n
        yield f"compare {prefix or '.'} {prefix}0062 0 0"
        yield f"compare {prefix}0000FFFF {prefix}0000D800 0 0"
    rng = random.Random(719)
    for _ in range(512):
        n = rng.randint(1, 128)
        units = rng.choices(["0000", "FFFF", "D83D", "DE00", "0041", "0042"], k=n)
        start = rng.randint(0, n)
        count = rng.randint(0, n - start)
        target = "".join(units[start:start + count]) or "."
        yield f"find {''.join(units)} {target} 0 {n}"
        yield f"find {''.join(units)} {target} {start} {count}"
    yield f"find {'0041' * 8192}0042 {'0041' * 2048}0042 0 8193"


def run(work, *args, data=None):
    result = subprocess.run(args, cwd=work, timeout=180, input=data, capture_output=True)
    if result.returncode:
        raise RuntimeError(f"{args[0]} exit {result.returncode}\n"
                           f"{result.stderr.decode(errors='replace')}\n"
                           f"{result.stdout[-1024:].decode(errors='replace')}")
    return result.stdout.decode(errors="replace").splitlines()


def verify(work, native):
    for source in ("Reference.csproj", "Reference.cs"):
        shutil.copyfile(HERE / source, work / source)
    sdk, = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise ValueError("requires .NET SDK 10")
    run(work, "dotnet", "build", "Reference.csproj", "-c", "Release", "--nologo", "-p:Platform=AnyCPU")
    dll = work / "bin/Release/net10.0/Reference.dll"
    inputs = list(cases())
    data = ("\n".join(inputs) + "\n").encode("ascii")
    expected = run(work, "dotnet", "--fx-version", "10.0.10", dll, data=data)
    observed = run(work, native, data=data)
    if len(expected) != len(inputs) or len(observed) != len(inputs):
        raise ValueError(f"inputs={len(inputs)} reference={len(expected)} native={len(observed)}")
    for i, (row, want, got) in enumerate(zip(inputs, expected, observed, strict=True), 1):
        if want != got:
            (work / "failure.txt").write_text(f"{row}\n{want}\n{got}\n", encoding="ascii")
            raise ValueError(f"case {i} {row!r}: expected {want!r}, received {got!r}")
    print("SDK", sdk, "Microsoft.NETCore.App 10.0.10", "Reference.dll",
          hashlib.sha256(dll.read_bytes()).hexdigest())
    print("TASK-019", len(inputs), "UTF-16 checks match,",
          sum(s.startswith("System.") for s in expected), "exceptions, input SHA256",
          hashlib.sha256(data).hexdigest())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    options = parser.parse_args()
    temporary = Path(tempfile.mkdtemp(prefix="novaclr-text-"))
    try:
        verify(temporary, options.native.resolve(strict=True))
    except BaseException:
        print("Failure retained in", temporary)
        raise
    shutil.rmtree(temporary)
