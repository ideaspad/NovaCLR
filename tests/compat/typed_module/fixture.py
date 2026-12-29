"""Build the TASK-014 suite or a typed metadata reference fixture."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
SUITE = HERE.parent / "csharp14" / "suite"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--interfaces", action="store_true")
    mode.add_argument("--shapes", action="store_true")
    args = parser.parse_args()
    output = args.output.resolve()
    source, project = SUITE, "CSharp14"
    if args.interfaces:
        source, project = HERE / "interfaces", "Interfaces"
    elif args.shapes:
        source, project = HERE.parent / "typed_signatures" / "shapes", "Shapes"
    output.parent.mkdir(parents=True, exist_ok=True)
    # Native toolchain environment variables can override AnyCPU and library paths.
    env = {key: value for key, value in os.environ.items() if key.upper() not in {"PLATFORM", "LIB"}}
    with tempfile.TemporaryDirectory(prefix="suite-", dir=output.parent) as tmp:
        work = Path(tmp)
        shutil.copytree(source, work, dirs_exist_ok=True, ignore=shutil.ignore_patterns("bin", "obj"))
        sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env,
                                      text=True, timeout=30).strip()
        if not sdk.startswith("10.0."):
            raise RuntimeError(f"Expected .NET SDK 10.0, got {sdk}")
        subprocess.run(
            ["dotnet", "build", project + ".csproj", "-c", "Release", "-p:NuGetAudit=false", "-m:2",
             "--disable-build-servers", "-v:q"],
            cwd=work, env=env, check=True, timeout=240,
        )
        dll = work / "bin" / "Release" / "net10.0" / (project + ".dll")
        digest = hashlib.sha256(dll.read_bytes()).hexdigest()
        if args.interfaces or args.shapes:
            rows = subprocess.check_output(["dotnet", dll], cwd=work, env=env, timeout=30)
            output.with_suffix(".txt").write_bytes(rows)
        dll.replace(output)
        print(f".NET SDK {sdk} {dll.name} SHA-256 {digest}")


if __name__ == "__main__":
    main()
