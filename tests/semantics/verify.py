"""Run from x64 Developer PowerShell. No generated files in the source tree."""

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
EXPECTED = [
    "7 -19 System.IndexOutOfRangeException System.IndexOutOfRangeException",
    "-15 37",
    "0 12",
    "-1 123",
    "0 System.IndexOutOfRangeException",
]


def verify(native: Path | None, c04: Path | None, cross_plan: Path | None = None,
           wasm_corelib: Path | None = None) -> None:
    if (cross_plan is None) != (wasm_corelib is None):
        raise ValueError("--cross-plan and --wasm-corelib must be provided together")
    with tempfile.TemporaryDirectory(prefix="novaclr-semantics-") as directory:
        work = Path(directory)

        def run(*args: str | Path) -> str:
            result = subprocess.run(args, check=True, cwd=work, timeout=120,
                                    env={**os.environ, "DOTNET_CLI_UI_LANGUAGE": "en"},
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                    encoding="utf-8", errors="replace")
            print(result.stdout, end="")
            return result.stdout.strip()

        sdk = run("dotnet", "--version")
        if not sdk.startswith("10."):
            raise RuntimeError("Use .NET SDK 10")
        run("dotnet", "build", ROOT / "tests/semantics/Wrapper.csproj", "-c", "Release",
            "--artifacts-path", work, "--nologo")
        dll = work / "bin/Wrapper/release/Wrapper.dll"
        print("Microsoft .NET", hashlib.sha256(dll.read_bytes()).hexdigest())
        lines = run("dotnet", "--fx-version", "10.0.10", dll).splitlines()
        if lines != ["10.0.10", *EXPECTED]:
            raise RuntimeError(f"Unexpected reference output {lines}")
        if native is not None:
            run(native.resolve(), "eh.bin", "expected.txt")
        core = Path((work / "corelib.txt").read_text(encoding="utf-8"))
        if c04 is not None:
            run(c04.resolve(), dll, core)
        if cross_plan is not None and wasm_corelib is not None:
            run(cross_plan.resolve(strict=True), dll, wasm_corelib.resolve(strict=True), core)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--native", type=Path, help="Path to compiled semantics test")
    parser.add_argument("--c04", type=Path, help="Path to internal C04 test")
    parser.add_argument("--cross-plan", type=Path, help="Native offline-plan test executable")
    parser.add_argument("--wasm-corelib", type=Path, help="Pinned experimental LLVM Wasm32 CoreLib")
    options = parser.parse_args()
    if (options.cross_plan is None) != (options.wasm_corelib is None):
        parser.error("--cross-plan and --wasm-corelib must be provided together")
    try:
        verify(options.native, options.c04, options.cross_plan, options.wasm_corelib)
    except subprocess.CalledProcessError as error:
        print(error.stdout)
        raise
