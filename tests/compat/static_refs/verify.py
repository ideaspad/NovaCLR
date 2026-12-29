"""Compare independent .NET 10 and NovaCLR runs for static reference fields."""

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
GROUPS = ("strings", "arrays", "classes", "delegates", "closures", "mixed", "twins", "broken")
SEEDS = (-7, 31)


def run(work, *args):
    env = {k: v for k, v in os.environ.items() if k.casefold() != "platform"}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    process = subprocess.run(args, cwd=work, env=env, timeout=150,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             encoding="utf-8", errors="replace")
    if process.returncode:
        raise RuntimeError(f"{Path(args[0]).name} exited {process.returncode}\n{process.stdout}")
    return process.stdout.strip()


def reference(work, output, group):
    traces = []
    calls = rows = 0
    for seed in SEEDS:
        # Each process starts with a fresh set of managed statics.
        version, count, size = run(work, "dotnet", "--fx-version", "10.0.14",
                                   output / "Oracle.dll", group, str(seed)).split()
        path = work / f"{group}-{seed}.txt"
        lines = path.read_text(encoding="utf-8").splitlines()
        if version != "10.0.14" or not lines or len(lines) != int(count):
            raise ValueError(f"invalid oracle output for {group}, seed {seed}")
        if sum(int(line.split()[1]) for line in lines) != int(size):
            raise ValueError(f"invalid oracle row count for {group}, seed {seed}")
        traces.append(path)
        calls += int(count)
        rows += int(size)
    print(f"Microsoft .NET 10.0.14 {group} calls={calls} rows={rows}", flush=True)
    return traces, f"replays=4 calls={calls * 2} rows={rows * 2}"


def verify(work, args):
    sdk = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise ValueError("requires .NET SDK 10")
    run(work, "dotnet", "build", HERE / "Oracle/Oracle.csproj", "-c", "Release",
        "--artifacts-path", work, "--nologo", "-p:NuGetAudit=false")
    output = work / "bin/Oracle/release"
    dll = output / "StaticRefs.dll"
    print(f"SDK {sdk} C# 14 Release StaticRefs.dll SHA256 {hashlib.sha256(dll.read_bytes()).hexdigest()}")
    native = args.native.resolve(strict=True) if args.native else None
    if native:
        print(f"NovaCLR C11 host SHA256 {hashlib.sha256(native.read_bytes()).hexdigest()}")
    failures = []
    for group in args.group or GROUPS:
        traces, expected = reference(work, output, group)
        if not native:
            continue
        try:
            actual = run(work, native, dll, *traces)
            if actual != expected:
                raise RuntimeError(f"expected {expected}, got {actual}")
            print(f"NovaCLR C11 {group} {actual} OK", flush=True)
        except (RuntimeError, subprocess.TimeoutExpired) as error:
            print(f"NovaCLR C11 {group} failed: {error}", file=sys.stderr, flush=True)
            failures.append(group)
    if failures:
        raise RuntimeError("static reference mismatches: " + ", ".join(failures))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--group", choices=GROUPS, action="append", help="repeat to select groups")
    parser.add_argument("--output", type=Path, help="keep traces and binaries in a new directory")
    args = parser.parse_args()
    try:
        if args.output:
            work = args.output.resolve()
            work.mkdir(parents=True)
            verify(work, args)
        else:
            with tempfile.TemporaryDirectory(prefix="novaclr-static-refs-") as folder:
                verify(Path(folder).resolve(), args)
    except (OSError, RuntimeError, ValueError, subprocess.TimeoutExpired) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
