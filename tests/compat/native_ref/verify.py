"""Check method-local ref nint and ref nuint calls against a width-matched .NET 10 oracle."""

import argparse
from hashlib import sha256
from pathlib import Path
import runpy
import shutil
import tempfile


HERE = Path(__file__).resolve().parent
run = runpy.run_path(str(HERE.parent / "typed_frames/verify.py"))["run"]
ENTRIES = {name + suffix for name in ("Local", "Argument", "Field", "Alias", "Return")
           for suffix in ("", "U")} | {"Int32", "Int64", "UInt64", "Identity"}


def reference(work, runtime):
    sdk = run(work, "sdk", "dotnet", "--version").strip()
    if not sdk.startswith("10."):
        raise RuntimeError(f"Expected .NET SDK 10, got {sdk}")
    run(work, "build", "dotnet", "build", HERE / "Oracle/Oracle.csproj", "--nologo", "-m:1",
        "-c", "Release", "-p:Platform=AnyCPU", "-p:DebugType=None",
        "-p:IncludeSourceRevisionInInformationalVersion=false", "--artifacts-path", work / "managed")
    oracle = work / "managed/bin/Oracle/release/Oracle.dll"
    image = oracle.with_name("NativeRef.dll")
    digest = sha256(image.read_bytes()).hexdigest()
    report = run(work, "oracle", runtime, oracle).strip()
    if not report.startswith(".NET 10.") or not report.endswith((" width=32", " width=64")):
        raise RuntimeError(f"Bad reference environment {report}")
    width = int(report[-2:])
    cases = {}
    for row in (work / "cases.tsv").read_text(encoding="utf-8").splitlines():
        owner, name, *values = row.split("\t")
        if owner != "NativeRef" or name in cases or len(values) != 5:
            raise ValueError(f"Malformed reference row {row!r}")
        cases[name] = tuple(map(int, values))
    if cases.keys() != ENTRIES:
        raise ValueError(f"Unexpected reference methods {cases.keys() ^ ENTRIES}")
    for suffix in ("", "U"):
        local = cases["Local" + suffix]
        if cases["Field" + suffix] != local or (cases["Argument" + suffix] == local) != (width == 32):
            raise AssertionError("Reference did not preserve the expected high-bit separation")
    print(f"SDK {sdk} {report} NativeRef.dll sha256 {digest}", flush=True)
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
    if frames != f"native_ref width={width} overloads=5 rejected=20 recovered=20":
        raise AssertionError(f"Unexpected frame checks or width mismatch {frames!r}")
    replay = run(work, "abi", *prefix, host, dll, "cases.tsv").splitlines()
    expected = {f"PASS NativeRef::{name} 5" for name in ENTRIES}
    if (len(replay) != len(expected) + 1 or set(replay[:-1]) != expected or
            replay[-1] != "NovaCLR priority methods=14 rows=70 exceptions=0"):
        raise AssertionError(f"Incomplete public ABI replay {replay!r}")
    if sha256(image.read_bytes()).hexdigest() != digest:
        raise RuntimeError("Fixture changed during comparison")
    print(frames)
    print(replay[-1])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, help="priority_plain host")
    parser.add_argument("--verifier", type=Path, help="compat_native_ref verifier")
    parser.add_argument("--runtime", type=Path, help="dotnet runtime matching the tested pointer width")
    parser.add_argument("--node", type=Path, help="Node executable for Emscripten hosts")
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
        work = Path(tempfile.mkdtemp(prefix="novaclr-native-ref-"))
    try:
        verify(work, args)
    except BaseException:
        print("Retained evidence in", work, flush=True)
        raise
    if not args.output:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
