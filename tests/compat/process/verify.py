"""Compare two isolated, disposable Windows children using synthetic variables only."""

import argparse
import ctypes
from pathlib import Path
import secrets
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent


def build(work):
    dotnet = shutil.which("dotnet")
    if not dotnet:
        raise RuntimeError("missing dotnet")
    for name in ("Oracle.csproj", "Program.cs"):
        shutil.copyfile(HERE / name, work / name)
    sdk = subprocess.check_output([dotnet, "--version"], cwd=work, text=True, timeout=30).strip()
    if not sdk.startswith("10."):
        raise RuntimeError("expected .NET 10 SDK")
    subprocess.run([dotnet, "build", "Oracle.csproj", "-c", "Release", "-p:Platform=AnyCPU",
                    "-p:NuGetAudit=false", "--disable-build-servers", "--nologo", "-v:q"],
                   cwd=work, check=True, timeout=150)
    print(f"SDK {sdk}, reference Microsoft.NETCore.App 10.0.10", flush=True)
    return [dotnet, "--fx-version", "10.0.10", work / "bin/Release/net10.0/Oracle.dll"]


def child(command, work, prefix, enabled):
    directory = ctypes.create_unicode_buffer(32768)
    length = ctypes.windll.kernel32.GetWindowsDirectoryW(directory, len(directory))
    if not 0 < length < len(directory):
        raise RuntimeError("Windows bootstrap directory unavailable")
    # Pass a replacement environment block. Never copy, inspect or update the parent's block.
    env = {"SystemRoot": directory.value, prefix + "Value": "synthetic-initial"}
    if enabled:
        env[prefix + "READY"] = "yes"
    with subprocess.Popen([*command, prefix], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL, cwd=work, env=env) as proc:
        try:
            out, _ = proc.communicate(timeout=20)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
            raise RuntimeError("child timed out") from None
        expected_exit = 23 if enabled else 77
        if proc.returncode != expected_exit or (not enabled and out):
            raise RuntimeError(f"unexpected child result, exit {proc.returncode}")
        if not enabled:
            return []
        rows = out.splitlines()
        if len(rows) != 34 or rows[0] != f"pid {proc.pid}".encode("ascii"):
            raise RuntimeError("incorrect child identity or incomplete report")
        if rows[-1] != b"clock 1":
            raise RuntimeError("clock regressed")
        return rows[1:]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--native", type=Path, required=True)
    native = [parser.parse_args().native.resolve(strict=True)]
    with tempfile.TemporaryDirectory(prefix="nova-process-") as path:
        work = Path(path)
        oracle = build(work)
        prefix = "NCLR_" + secrets.token_hex(16) + "_"
        for command in (oracle, native):
            child(command, work, prefix, False)
        first = None
        for _ in range(2):
            expected = child(oracle, work, prefix, True)
            actual = child(native, work, prefix, True)
            if first is not None and expected != first:
                raise RuntimeError("child environments not independent")
            first = expected
            for i, (left, right) in enumerate(zip(expected, actual), 2):
                if left != right:
                    raise RuntimeError(f"difference in row {i}, {left.split()[0].decode('ascii')}")
        print("process: 2 rounds, 34 checks per child, exit 23, 2 refused starts (77)")


if __name__ == "__main__":
    main()
