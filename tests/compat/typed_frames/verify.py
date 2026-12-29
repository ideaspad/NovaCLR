"""Compare one trusted C# 14 fixture with the typed interpreter and both scalar ABI paths."""

import argparse
from hashlib import sha256
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

from stream_contexts import verify as streams


INPUTS = (-2147483648, -19, -1, 0, 1, 2, 7, 2147483647)
SEQUENCE_MASKS = {"Sequences": 15, "Adapt": 15, "ContextViews": 15, "SuspendedViews": 255}
METHODS = ("Run", "Native", "Cleanup", "Instance", "Aggregate", "Suspended", "Interior") + tuple(SEQUENCE_MASKS)
METHODS += ("WideJoin", "UnsignedJoin", "SingleJoin", "DoubleJoin")
if os.name == "nt":
    METHODS += ("Varargs",)


def run(work, name, *command):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en-US"
    output = work / f"{name}.txt"
    errors = work / f"{name}.log"
    with output.open("wb") as stdout, errors.open("wb") as stderr:
        task = subprocess.run(command, cwd=work, env=env, stdout=stdout,
                              stderr=stderr, check=False, timeout=150)
    if task.returncode:
        print(output.read_text(encoding="utf-8", errors="replace"))
    print(errors.read_text(encoding="utf-8", errors="replace"), end="", flush=True)
    task.check_returncode()
    return output.read_text(encoding="utf-8")


def rows(report, columns):
    parsed = {}
    for line in report.splitlines():
        method, value, *results = line.split("\t")
        key = (method, int(value))
        if key in parsed or len(results) != columns:
            raise ValueError(f"Duplicate or malformed record {line!r}")
        parsed[key] = tuple(map(int, results))
    expected = {(name, arg) for name in METHODS for arg in INPUTS}
    if parsed.keys() != expected:
        raise ValueError(f"Different input set {parsed.keys() ^ expected}")
    return parsed


def build_fixture(work):
    for name in ("TypedFrames.cs", "SequenceCases.cs", "TypedFrames.csproj"):
        shutil.copyfile(HERE / name, work / name)
    # Reuse the stream fixture's assembly generator. Keep its project under
    # obj so the SDK will not include its source in the caller.
    scratch = work / "obj"
    scratch.mkdir()
    payload = streams.build(scratch / "payload", "StreamPayload",
                            "public static class Marker { }\n", b"\x23\x98\xe4")
    body = streams.array(payload.read_bytes())
    (work / "SequencePayload.cs").write_text(
        "public static partial class TypedFrames\n{\n"
        "    private static byte[] SequencePayload()\n    {\n"
        f"        {body}\n"
        "    }\n}\n", encoding="utf-8", newline="\n")
    run(work, "build", "dotnet", "build", "TypedFrames.csproj", "--nologo", "-m:1",
        "-c", "Release", "-p:NuGetAudit=false", "-p:Platform=AnyCPU")
    return work / "bin/Release/net10.0/TypedFrames.dll"


def check_sequences(oracle):
    for name, mask in SEQUENCE_MASKS.items():
        if any(oracle[name, x] != (x ^ mask,) for x in INPUTS):
            raise AssertionError(f"Reference fixture did not exercise all {name} checks")


def verify(work, verifier, host):
    sdk = run(work, "sdk", "dotnet", "--version").strip()
    if not sdk.startswith("10."):
        raise RuntimeError(f"Expected .NET SDK 10, got {sdk}")
    image = build_fixture(work)
    fingerprint = sha256(image.read_bytes()).hexdigest()
    print(f"SDK {sdk} TypedFrames.dll sha256 {fingerprint}", flush=True)
    relative = image.relative_to(work)
    expected = rows(run(work, "oracle", "dotnet", relative), 1)
    if not (work / "oracle.log").read_text(encoding="utf-8").startswith("Microsoft.NETCore.App 10."):
        raise RuntimeError("Reference process did not use .NET 10")
    check_sequences(expected)
    typed = rows(run(work, "typed", verifier, relative), 1)
    abi = rows(run(work, "abi", host, relative), 2)
    for name in ("oracle", "typed", "abi"):
        messages = (work / f"{name}.log").read_text(encoding="utf-8").splitlines()
        if messages.count("System.OverflowException") != 1:
            raise AssertionError(f"{name} did not report the suspended caller's overflow exactly once")
    if sha256(image.read_bytes()).hexdigest() != fingerprint:
        raise RuntimeError("Fixture changed during comparison")
    for key, value in expected.items():
        actual = typed[key] + abi[key]
        if actual != value * 3:
            raise AssertionError(f"{key} expected {value[0]} got typed, scalar, batch {actual}")
    print(f"TASK-026 {len(expected)} rows match on typed, scalar and batch paths")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("verifier", type=Path)
    parser.add_argument("host", type=Path)
    parser.add_argument("--keep", type=Path, help="New output directory for a retained run")
    args = parser.parse_args()
    verifier = args.verifier.resolve(strict=True)
    host = args.host.resolve(strict=True)
    if args.keep:
        work = args.keep.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-typed-frames-"))
    try:
        verify(work, verifier, host)
    except BaseException:
        print("Retained evidence in", work, flush=True)
        raise
    if not args.keep:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
