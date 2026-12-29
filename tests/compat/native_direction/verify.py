"""Compare static integer in/out calls on a single C# 14 assembly and the public ABI."""

import argparse
from hashlib import sha256
from pathlib import Path
import runpy
import shutil
import tempfile


HERE = Path(__file__).resolve().parent
run = runpy.run_path(str(HERE.parent / "typed_frames/verify.py"))["run"]
ENTRIES = {"ReadonlyFields", "Native", "Unsigned", "Int64", "UInt64", "Int32",
           "Alias", "Branch", "CatchWritten", "CatchUnassigned"}


def check_cases(work, width):
    cases = {}
    for row in (work / "cases.tsv").read_text(encoding="utf-8").splitlines():
        owner, name, *values = row.split("\t")
        if owner != "NativeDirection" or name in cases or len(values) != 5:
            raise ValueError(f"Malformed reference row {row!r}")
        cases[name] = tuple(map(int, values))
    if cases.keys() != ENTRIES:
        raise ValueError(f"Unexpected reference methods {cases.keys() ^ ENTRIES}")
    if cases["Native"] != cases["Int64" if width == 64 else "Int32"]:
        raise AssertionError("Signed native values did not match the reference width")
    if (cases["Unsigned"] == cases["UInt64"]) != (width == 64):
        raise AssertionError("Unsigned high-bit coverage missing")
    if cases["Alias"][:3] != (10, 13, 7) or cases["Branch"][:3] != (9, 10, 0):
        raise AssertionError("Missing alias or branch coverage")
    # MaxValue is the sole input that overflows inside Checked, after the write.
    written, unassigned = cases["CatchWritten"], cases["CatchUnassigned"]
    if written[:-1] != unassigned[:-1] or written[-1] != (2147483647 ^ 37) or unassigned[-1] != -2147483648:
        raise AssertionError("The two catch paths did not observe the expected write")


def check_parameters(work):
    # Oracle writes one row per MethodDef. Keep the ordinary ref and in/out
    # controls separate even though their stack carriers have the same width.
    flags = {"Read": "In", "Seed": "Out,None", "Change": "None",
             "Copy": "In,Out", "Relay": "In,Out,None"}
    controls = {"Pair": "Out,Out,None", "Either": "Out,None", "Checked": "Out,None"}
    groups = {name: set() for name in flags}
    skipped = set()
    for row in (work / "il.tsv").read_text(encoding="utf-8").splitlines():
        token, signature, _body, initialized, directions = row.split("\t")
        method, _, parameters = signature.partition("(")
        name = method.split()[-1]
        if name in flags:
            first = parameters.split()[0]
            if directions != flags[name] or first in groups[name]:
                raise AssertionError(f"Unexpected parameter directions at {token} {signature!r}")
            groups[name].add(first)
        elif name not in ENTRIES and directions != controls.pop(name, None):
            raise AssertionError(f"Unexpected helper at {token} {signature!r}")
        if name in ENTRIES and initialized == "False":
            skipped.add(name)
    types = {"IntPtr", "UIntPtr", "Int32", "Int64", "UInt64"}
    if controls or any(methods != types for methods in groups.values()):
        raise AssertionError("Expected five distinct integer overloads of each helper")
    if not (ENTRIES - {"ReadonlyFields"}) <= skipped:
        raise AssertionError("Expected SkipLocalsInit on each out caller")


def reference(work, runtime):
    sdk = run(work, "sdk", "dotnet", "--version").strip()
    if not sdk.startswith("10."):
        raise RuntimeError(f"Expected .NET SDK 10, got {sdk}")
    run(work, "build", "dotnet", "build", HERE / "Oracle/Oracle.csproj", "--nologo", "-m:1",
        "-c", "Release", "-p:Platform=AnyCPU", "-p:DebugType=None",
        "-p:IncludeSourceRevisionInInformationalVersion=false", "--artifacts-path", work / "managed")
    oracle = work / "managed/bin/Oracle/release/Oracle.dll"
    image = oracle.with_name("NativeDirection.dll")
    digest = sha256(image.read_bytes()).hexdigest()
    report = run(work, "oracle", runtime, "--fx-version", "10.0.14", oracle).strip()
    if report not in (".NET 10.0.14 width=32", ".NET 10.0.14 width=64"):
        raise RuntimeError(f"Unexpected reference environment {report!r}")
    width = int(report[-2:])
    check_cases(work, width)
    check_parameters(work)
    print(f"SDK {sdk} {report} NativeDirection.dll sha256 {digest}", flush=True)
    return image, digest, width


def verify(work, args):
    runtime = args.runtime.resolve(strict=True) if args.runtime else "dotnet"
    image, digest, width = reference(work, runtime)
    if args.reference_only:
        return
    prefix = [args.node.resolve(strict=True)] if args.node else []
    verifier = args.verifier.resolve(strict=True)
    host = args.native.resolve(strict=True)
    dll = image.relative_to(work).as_posix()
    frames = run(work, "frames", *prefix, verifier, dll).strip()
    if frames != f"native_direction width={width} rejected=34 recovered=34":
        raise AssertionError(f"Unexpected frame checks or width mismatch {frames!r}")
    replay = run(work, "abi", *prefix, host, dll, "cases.tsv").splitlines()
    expected = {f"PASS NativeDirection::{name} 5" for name in ENTRIES}
    if (len(replay) != len(expected) + 1 or set(replay[:-1]) != expected or
            replay[-1] != "NovaCLR priority methods=10 rows=50 exceptions=0"):
        raise AssertionError(f"Incomplete public ABI replay {replay!r}")
    if sha256(image.read_bytes()).hexdigest() != digest:
        raise RuntimeError("Fixture changed during comparison")
    print(frames)
    print(replay[-1])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, help="priority_plain host")
    parser.add_argument("--verifier", type=Path, help="compat_native_direction verifier")
    parser.add_argument("--runtime", type=Path, help="dotnet runtime matching the tested pointer width")
    parser.add_argument("--node", type=Path, help="Node executable for Emscripten clients")
    parser.add_argument("--output", type=Path, help="New directory to retain the replay")
    parser.add_argument("--reference-only", action="store_true")
    args = parser.parse_args()
    if args.reference_only and (not args.output or args.native or args.verifier or args.node):
        parser.error("--reference-only requires --output and excludes host arguments")
    if not args.reference_only and not (args.native and args.verifier):
        parser.error("expected --native and --verifier")
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-native-direction-"))
    try:
        verify(work, args)
    except BaseException:
        print("Retained evidence in", work, flush=True)
        raise
    if not args.output:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
