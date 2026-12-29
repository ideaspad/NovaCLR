"""Compare public NovaCLR calls for RuntimeType casts, generic queries and Nullable.GetUnderlyingType."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent


def run(work, native):
    for name in ("Program.cs", "InstanceOf.csproj"):
        shutil.copyfile(HERE / name, work / name)
    for peer in ("Left", "Right"):
        directory = work / peer
        directory.mkdir()
        shutil.copyfile(HERE.parent / "matrix_cast" / "Peer.cs", directory / "Peer.cs")
        shutil.copyfile(HERE.parent / "matrix_cast" / "Peer.csproj", directory / (peer + ".csproj"))
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env, text=True, timeout=30).strip()
    if not sdk.startswith("10.0."):
        raise RuntimeError("requires .NET 10 SDK")
    runtimes = subprocess.check_output(["dotnet", "--list-runtimes"], cwd=work, env=env, text=True, timeout=30)
    runtime = "Microsoft.NETCore.App 10.0.14 ["
    locations = [row[len(runtime):-1] for row in runtimes.splitlines() if row.startswith(runtime) and row.endswith("]")]
    if len(locations) != 1:
        raise RuntimeError("requires the .NET 10.0.14 shared runtime")
    core = Path(locations[0]) / "10.0.14"
    for name in ("System.Private.CoreLib.dll", "System.Runtime.dll"):
        print(name, "SHA-256", hashlib.sha256((core / name).read_bytes()).hexdigest(), flush=True)
    subprocess.run(["dotnet", "build", "InstanceOf.csproj", "-c", "Release", "-p:NuGetAudit=false",
                    "-m:1", "--disable-build-servers", "-v:q"], cwd=work, env=env, check=True, timeout=240)
    sample = work / "bin/Release/net10.0/InstanceOf.dll"
    print("SDK", sdk, "InstanceOf.dll SHA-256", hashlib.sha256(sample.read_bytes()).hexdigest(), flush=True)
    rows = work / "expected.txt"
    output = subprocess.check_output(["dotnet", "--fx-version", "10.0.14", sample], cwd=work, env=env, timeout=60)
    rows.write_bytes(output)
    if len(output.splitlines()) != 49:
        raise RuntimeError("expected 49 type test reference rows")
    for row in output.splitlines():
        # A failed condition in a reflection probe returns a constant error.
        fields = row.split()
        if len(fields) != 15 or len(set(fields[2::2])) == 1:
            raise RuntimeError("unexpected reference result " + row.decode("ascii"))
    if native:
        for left, right in (("Left", "Right"), ("Right", "Left")):
            subprocess.run([native.resolve(), sample, rows, sample.with_name(left + ".dll"),
                            sample.with_name(right + ".dll"), core / "System.Private.CoreLib.dll",
                            core / "System.Runtime.dll"], cwd=work, check=True, timeout=90)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    work = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="instance-of-")).resolve()
    if args.output:
        work.mkdir()
    try:
        run(work, args.native)
    except BaseException:
        print("Retained failed fixture", work, flush=True)
        raise
    if not args.output:
        if work.parent != Path(tempfile.gettempdir()).resolve() or work.is_symlink():
            raise RuntimeError("temporary fixture location changed")
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
