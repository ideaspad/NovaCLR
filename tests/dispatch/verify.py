"""Build a fresh net10.0 fixture and check the internal dispatch service.

Run python tests/dispatch/verify.py --native <dispatch_test.exe> in the
Windows x64 .NET 10.0.10 test environment. Nonzero exit retains the fixture.
"""

import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile


def run(args, work):
    process = subprocess.run(args, cwd=work, capture_output=True, encoding="utf-8",
                             errors="replace", timeout=120)
    if process.returncode:
        raise RuntimeError(f"{Path(args[0]).name} exited {process.returncode}\n"
                           f"{process.stdout}\n{process.stderr}")
    return process.stdout.strip().splitlines()


def verify(native, work):
    root = Path(__file__).resolve().parent
    for name in ("Dispatch.csproj", "Dispatch.cs"):
        shutil.copyfile(root / name, work / name)
    sdk, = run(["dotnet", "--version"], work)
    if not sdk.startswith("10."):
        raise RuntimeError("Use the .NET 10 SDK")
    dotnet = Path(shutil.which("dotnet")).resolve()
    core = dotnet.parent / "shared/Microsoft.NETCore.App/10.0.10/System.Private.CoreLib.dll"
    if not core.is_file():
        raise RuntimeError("Missing Microsoft.NETCore.App 10.0.10 win-x64")
    run(["dotnet", "build", "Dispatch.csproj", "-c", "Release"], work)
    dll = work / "bin/Release/net10.0/Dispatch.dll"
    print("SDK", sdk, "Dispatch.dll sha256", hashlib.sha256(dll.read_bytes()).hexdigest())
    args = ["dotnet", "exec", "--fx-version", "10.0.10", dll]
    reference = run(args, work)
    if reference != ["4325376 -393216 -393216 -131072 33423360", "26 4"]:
        raise RuntimeError(f"Reference mismatch {reference}")
    names = ["direct", "virtual", "interface", "delegate", "box"]
    expected = [f"{name} 262144 {262144 if name == 'box' else 0} {total}"
                for name, total in zip(names, reference[0].split(), strict=True)]
    actual = run([native, dll, core], work)
    print("NovaCLR internal dispatch, target entries, boxes, sum", *actual, sep="\n")
    if actual != expected:
        raise RuntimeError(f"Expected {expected}, got {actual}")
    return sdk, dll, core


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    args = parser.parse_args()
    native = args.native.resolve(strict=True)
    work = Path(tempfile.mkdtemp(prefix="novaclr-dispatch-"))
    try:
        verify(native, work)
    except BaseException:
        print("Failed fixture retained in", work)
        raise
    shutil.rmtree(work)


if __name__ == "__main__":
    main()
