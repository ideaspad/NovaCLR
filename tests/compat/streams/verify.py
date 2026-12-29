"""TASK-044 sync MemoryStream operation and failure-state comparison."""
import argparse
import hashlib
from pathlib import Path
import random
import shutil
import subprocess
import tempfile


def scenarios():
    yield ["grow -1", "null -1 -1", "fixed -1 -1 1 1", "fixed 2 -1 1 1",
           "fixed 31 2 1 1", "fixed 2147483647 2147483647 1 1", "fixed 32 0 1 1",
           "segment", "next", "read 0 1", "write 0 0", "byte 1", "buffer"]
    yield ["grow 1", "byte 1", "byte 255", "position 255", "byte 123", "byte 10",
           "size 9", "size 24", "capacity 24", "position 40", "write 16 0",
           "size 0", "capacity 0", "size 700", "size 25", "capacity 32", "buffer"]
    for op in ("read-own", "write-own"):
        for offset in (2, 4, 6):
            for width in range(1, 14):
                yield ["fixed 4 12 1 1", f"{op} {offset} {width}", "buffer"]
    yield ["fixed 4 12 1 1", "position 4", "read-own 6 12", "buffer"]
    yield ["fixed 4 12 1 1", "size 0", "position 3", "write-own 7 3", "size 1",
           "position 7", "byte 9", "size 0", "size 12", "buffer"]
    for initial in ("grow 0", "fixed 3 5 1 1", "fixed 3 5 0 0"):
        yield [initial, "seek 0 0", "seek 2 1", "seek -1 2", "seek -30 1", "seek 0 3",
               "seek 9223372036854775807 1", "seek -9223372036854775808 1",
               "seek 9223372036854775807 3", "position 2147483648", "position -1",
               "position 2147483647" if initial == "grow 0" else "position 2147483644",
               "next", "byte 0", "write 0 1", "seek 1 1", "position 0", "read 3 11"]
        if initial.startswith("fixed"):
            yield [initial, "position 2147483647", "size 2147483647", "size 6",
                   "capacity 3", "capacity 5", "capacity 8", "size 1", "segment"]
        for closed in (False, True):
            seq = [initial, "write 0 4", "seek 0 0", "read 2 12", "next", "read 0 12"]
            if closed:
                seq += ["close", "close"]
            for op in ("read", "write"):
                seq += [f"{op}-null -1 -1", f"{op} -1 -1", f"{op} 0 -1",
                        f"{op} 2147483647 2147483647", f"{op} 17 0", f"{op} 13 4",
                        f"{op} 16 0", f"{op} 0 1"]
            yield seq + ["getpos", "getsize", "getcap", "position -1", "position 2147483648",
                         "position 2", "size -1", "size 2147483648", "size 2", "capacity -1",
                         "capacity 0", "byte 3", "next", "seek 0 4", "flush", "buffer", "segment"]

    rng = random.Random(0x4400)
    for initial in ("grow 0", "grow 17", "fixed 3 23 1 1", "fixed 3 23 1 0", "fixed 1 16 0 1"):
        for _ in range(8):
            seq = [initial]
            for _ in range(80):
                op = rng.choice(("position", "read", "write", "seek", "size", "capacity",
                                 "read-own", "write-own", "next", "byte", "segment", "buffer"))
                if op.startswith(("read", "write")):
                    seq.append(f"{op} {rng.randrange(-1, 10)} {rng.randrange(-1, 13)}")
                elif op == "seek":
                    seq.append(f"seek {rng.randrange(-24, 26)} {rng.randrange(3)}")
                elif op in ("position", "capacity", "size"):
                    seq.append(f"{op} {rng.randrange(-1, 36)}")
                elif op == "byte":
                    seq.append(f"byte {rng.randrange(256)}")
                else:
                    seq.append(op)
            yield seq


def transfers():
    # split keeps the first stream as destination 1. 0 denotes null, 2 self.
    for setup in (["grow 0"], ["grow 5", "position 8"], ["fixed 7 4 1 1"],
                  ["fixed 5 15 1 0", "position 3"], ["fixed 5 15 0 0"], ["close"]):
        for src in (["fixed 2 9 0 0"], ["grow 2", "write 2 11"], ["grow 0"]):
            for pos in (0, 3, 20):
                yield [*setup, "split", *src, f"position {pos}", "copy 1 1", "copy-default 1",
                       "transfer 1", "swap", "segment", "swap", "position 0", "copy 1 2147483647"]
        for source in ([], ["close"]):
            yield [*setup, "split", "fixed 4 8 1 1", *source, "copy 0 0", "copy 1 0",
                   "copy 1 -1", "copy-default 0", "transfer 0", "copy 1 2", "transfer 1"]

    for start in (0, 1, 4, 8, 12):
        for initial in (["grow 8", "write 0 8"], ["fixed 6 8 1 0"], ["fixed 4 8 0 1"]):
            yield [*initial, f"position {start}", "copy 2 1", "buffer", f"position {start}",
                   "transfer 2", "buffer", "close", "copy 2 0", "copy 2 1", "transfer 2"]
    for offset in (2, 4, 6):
        for width in range(1, 14):
            yield [f"fixed {offset} 18 1 1", "split", f"fixed 4 {width} 0 0", "copy 1 2",
                   "swap", "position 0", "swap", "transfer 1"]
            yield ["fixed 4 12 1 1", f"exact-own {offset} {width}", "position 0",
                   f"minimum-own {offset} {width} 1 1"]
    for closed in ([], ["close"]):
        yield ["fixed 2 6 0 0", *closed, "exact-null -1 -1", "exact -1 -1", "exact 15 2",
               "exact 16 0", "exact 2 9", "exact 0 1", "minimum 2 8 -1 0",
               "minimum 2 8 9 1", "minimum 2 8 0 1", "minimum 2 8 1 1"]
    for minimum in (0, 1, 3, 4, 8):
        for strict in (0, 1):
            yield ["fixed 2 6 0 0", "position 3", f"minimum 3 8 {minimum} {strict}",
                   "next", "position 0", "minimum 0 5 1 1", "exact 2 3", "next"]
    yield ["grow 0", "position 2147483647", "split", "fixed 4 3 0 1",
           "copy 1 2", "transfer 1", "swap", "position 0", "swap", "transfer 1"]


def run(work, *args, data="", code=0):
    proc = subprocess.run(args, cwd=work, input=data, capture_output=True, timeout=180,
                          encoding="utf-8", errors="replace")
    if proc.returncode != code:
        raise RuntimeError(f"{args} exited {proc.returncode}\n{proc.stdout[-2048:]}\n{proc.stderr}")
    return proc.stdout.splitlines()


def verify(work, native):
    for name in ("Reference.csproj", "Program.cs"):
        shutil.copyfile(Path(__file__).parent / name, work / name)
    sdk = run(work, "dotnet", "--version")[-1]
    if not sdk.startswith("10."):
        raise ValueError(f".NET SDK 10 required, found {sdk}")
    run(work, "dotnet", "build", "-c", "Release", "-m:1", "-p:Platform=AnyCPU", "-p:NuGetAudit=false",
        "--disable-build-servers", "-o", "out")
    reference = work / "out/Reference.dll"
    cases = [*scenarios(), *transfers()]
    lines = [line for seq in cases for line in ["reset", *seq]]
    data = "\n".join(lines) + "\n"
    print(f"SDK {sdk}, reference={hashlib.sha256(reference.read_bytes()).hexdigest()}, "
          f"native={hashlib.sha256(native.read_bytes()).hexdigest()}, "
          f"inputs={hashlib.sha256(data.encode()).hexdigest()}", flush=True)
    expected = run(work, "dotnet", "--fx-version", "10.0.10", reference, data=data)
    actual = run(work, native, data=data)
    if len(actual) != len(lines) or len(expected) != len(lines):
        raise ValueError(f"Trace length: input {len(lines)}, .NET {len(expected)}, native {len(actual)}")
    start = 0
    for i, (op, left, right) in enumerate(zip(lines, expected, actual, strict=True)):
        if op == "reset":
            start = i
        if left != right:
            trace = "\n".join(lines[start:i+1])
            raise ValueError(f"Row {i+1}\n{trace}\n.NET {left}\nnative {right}")
    invalid = ("", "unknown\n", "read 1\n", "write 1 2 3\n", "size 9223372036854775808\n",
               "swap\n", "copy 1 2\n", "transfer 4\n", "minimum 0 4 1\n")
    for bad in invalid:
        run(work, native, data=bad, code=2)
    failures = sum("Exception:" in row for row in expected)
    print(f"MemoryStream OK: {len(cases)} scenarios, {len(lines)} rows including "
          f"{failures} exceptions, {len(invalid)} malformed inputs rejected")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="novaclr-streams-") as scratch:
        verify(Path(scratch), options.native.resolve(strict=True))
