"""Compile .NET 10 generic call sites and compare a native MethodSpec consumer."""

import argparse
import hashlib
from pathlib import Path
import subprocess
import tempfile


def build(work: Path, changed: bool) -> tuple[Path, Path]:
    project = Path(__file__).resolve().with_name("GenericCases.csproj")
    work.mkdir(exist_ok=True)
    flags = ["-p:DefineConstants=NEXT"] if changed else []
    subprocess.run(["dotnet", "build", project, "-c", "Release", "--artifacts-path", work, *flags],
                   check=True, cwd=work, timeout=120)
    dll = work / "bin/GenericCases/release/GenericCases.dll"
    print("GenericCases.dll", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    output = subprocess.check_output(["dotnet", "--fx-version", "10.0.10", dll],
                                     cwd=work, timeout=60, text=True)
    print("Microsoft .NET 10.0.10", output, sep="\n", flush=True)
    if output.splitlines() != ["-17 23 9 3 8", "True True True True", "True True 4 7",
                               "-15 True 21 True", f"True True {changed}"]:
        raise RuntimeError("Unexpected generic reference results")
    return dll, work / "calls.txt"


def verify(native: Path | None) -> None:
    with tempfile.TemporaryDirectory(prefix="novaclr-generics-") as directory:
        work = Path(directory)
        sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, timeout=30, text=True)
        if not sdk.startswith("10."):
            raise RuntimeError("Use .NET SDK 10")
        print("SDK", sdk.strip(), flush=True)
        dll, calls = build(work / "base", False)
        next_dll, next_calls = build(work / "next", True)
        if calls.read_bytes() != next_calls.read_bytes():
            raise RuntimeError("Expected identical MethodSpec and MethodDef tokens")
        if native:
            subprocess.run([native.resolve(), dll, calls, next_dll], cwd=work, check=True, timeout=90)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--native", type=Path)
    verify(parser.parse_args().native)
