"""Check thread-static view lifetimes against fresh .NET 10.0.14 executions."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
METHODS = ("SuspendedStore", "SuspendedFilter")
INPUTS = (0, 1, -1, -2147483648, 2147483647)


def run(work, *args):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    proc = subprocess.run(args, cwd=work, capture_output=True, timeout=300, env=env)
    if proc.returncode:
        raise RuntimeError(f"{args[0]} exited {proc.returncode}\n" +
                           (proc.stdout + proc.stderr).decode("utf-8", errors="replace"))
    return proc.stdout.decode("utf-8").splitlines()


def prepare(work):
    sdk, = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise ValueError("Requires a .NET 10 SDK")
    print("SDK", sdk, flush=True)
    for name in ("ViewStatics.csproj", "ViewStatics.cs", "Program.cs"):
        shutil.copyfile(HERE / name, work / name)
    run(work, "dotnet", "build", "ViewStatics.csproj", "-c", "Release", "--nologo",
        "-m:1", "-p:NuGetAudit=false", "--disable-build-servers")
    dll = work / "bin/Release/net10.0/ViewStatics.dll"
    rows = run(work, "dotnet", "exec", "--fx-version", "10.0.14", dll)
    if len(rows) != len(METHODS) + len(INPUTS):
        raise ValueError("Missing or duplicate reference rows")
    for row, name in zip(rows[:len(METHODS)], METHODS, strict=True):
        owner, method, *values = row.split("\t")
        if (owner, method) != ("ViewStatics", name) or len(values) != len(INPUTS):
            raise ValueError(f"Unexpected public row {row}")
    details = []
    for row, value in zip(rows[len(METHODS):], INPUTS, strict=True):
        tag, *fields = row.split("\t")
        if tag != "probe" or len(fields) != 6 or int(fields[0]) != value:
            raise ValueError(f"Unexpected probe row {row}")
        details.append("\t".join(str(int(field)) for field in fields))
    public = work / "cases.tsv"
    internal = work / "probe.tsv"
    public.write_text("\n".join(rows[:len(METHODS)]) + "\n", encoding="ascii")
    internal.write_text("\n".join(details) + "\n", encoding="ascii")
    print(dll.name, "SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    return dll, public, internal


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--native-test", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--reference-only", action="store_true")
    options = parser.parse_args()
    if options.reference_only:
        if not options.output or options.plain or options.native_test:
            parser.error("--reference-only needs only --output")
    elif not (options.plain and options.native_test):
        parser.error("pass both --plain and --native-test")
    if options.output:
        work = options.output.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-static-views-")).resolve()
    try:
        dll, public, internal = prepare(work)
        if options.reference_only:
            return
        expected = [f"PASS ViewStatics::{method} 5" for method in METHODS]
        expected.append("NovaCLR priority methods=2 rows=10 exceptions=0")
        if run(work, options.plain.resolve(strict=True), dll, public) != expected:
            raise ValueError("Unexpected public host output")
        print(*expected, sep="\n")
        print(*run(work, options.native_test.resolve(strict=True), dll, internal), sep="\n")
    except Exception:
        print("Retained evidence in", work)
        raise
    if not options.output:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
