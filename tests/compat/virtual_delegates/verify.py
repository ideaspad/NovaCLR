"""Run a C# 14 virtual delegate fixture through .NET 10 and NovaCLR's public ABI."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
METHODS = {"Virtual", "NullTarget", "Compare", "Remove", "Catch", "Propagate", "Closure",
           "Inspect", "ObjectEquals", "CaptureTargets", "Dynamic", "Empty",
           "RemoveOverlap", "RemoveCascade", "RemoveRepeated", "RemoveMismatch",
           "Snapshot", "SnapshotDispatch", "ListRecombine", "Cloned", "ListBounds",
           "ArrayMismatch", "ArrayLengths", "NullSnapshot",
           "OpenStatic", "ClosedStatic", "NullStatic", "ObjectStatic", "SnapshotScopes"}


def prepare(root):
    for name in ("Fixture", "Oracle"):
        folder = root / name
        folder.mkdir()
        for ext in (".cs", ".csproj"):
            shutil.copyfile(HERE / (name + ext), folder / (name + ext))
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=root, env=env,
                                  text=True, timeout=30).strip()
    if not sdk.startswith("10."):
        raise RuntimeError(f"expected .NET SDK 10, got {sdk}")
    subprocess.run(["dotnet", "build", "Oracle", "-c", "Release", "--nologo", "-v:q",
                    "-p:NuGetAudit=false", "--disable-build-servers"],
                   cwd=root, env=env, check=True, timeout=180)
    folder = root / "Oracle/bin/Release/net10.0"
    dll = folder / "Fixture.dll"
    data = subprocess.check_output(["dotnet", "--fx-version", "10.0.10", folder / "Oracle.dll"],
                                   cwd=root, env=env, timeout=45)
    rows = [row.split() for row in data.decode("ascii").splitlines()]
    keys = {(method, int(arg)) for method, arg, _ in rows}
    expected = {(name, x) for name in METHODS
                for x in (-2147483648, -37, -1, 0, 1, 2, 43, 2147483647)}
    if len(rows) != len(expected) or keys != expected:
        raise ValueError("incomplete reference")
    reference = root / "cases.txt"
    reference.write_bytes(data)
    print(f"SDK {sdk}, .NET 10.0.10, DLL SHA-256 {hashlib.sha256(dll.read_bytes()).hexdigest()}, "
          f"cases SHA-256 {hashlib.sha256(data).hexdigest()}", flush=True)
    return dll, reference


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--native", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="novaclr-virtual-delegates-") as folder:
        dll, reference = prepare(Path(folder))
        subprocess.run([args.native.resolve(strict=True), dll, reference], check=True, timeout=60)


if __name__ == "__main__":
    main()
