"""Compare a closed CoreLib CollectionsMarshal.AsSpan<int> plan with .NET 10.0.14.

Build compat_list_span and pass --native EXE. Use --out NEW for retained
evidence. The fixture exercises the private typed plan, not the public ABI.
"""
import argparse
from hashlib import sha256
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"


def compare(native, output):
    output.mkdir(parents=True, exist_ok=False)
    (output / "global.json").write_text(
        '{"sdk":{"version":"10.0.403","rollForward":"disable"}}\n', encoding="utf-8")
    (output / "Oracle.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup>'
        '<TargetFramework>net10.0</TargetFramework><OutputType>Exe</OutputType>'
        '<LangVersion>14</LangVersion><NuGetAudit>false</NuGetAudit>'
        '</PropertyGroup></Project>\n', encoding="utf-8")
    shutil.copyfile(Path(__file__).with_name("ListSpanOracle.cs.in"), output / "Program.cs")
    env = {key: value for key, value in os.environ.items() if key.upper() not in {"PLATFORM", "LIB"}}
    env.update(DOTNET_NOLOGO="1", DOTNET_CLI_TELEMETRY_OPTOUT="1")
    subprocess.run(["dotnet", "build", "-c", "Release", "-m:1", "--disable-build-servers"],
                   cwd=output, env=env, check=True, timeout=240)
    reference = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", "bin/Release/net10.0/Oracle.dll"],
                               cwd=output, env=env, capture_output=True, timeout=60, check=True)
    (output / "oracle.txt").write_bytes(reference.stdout)
    (output / "identity.txt").write_bytes(reference.stderr)
    identity, body, path = reference.stderr.decode("utf-8").splitlines()
    patch, span, add = identity.split()
    core = Path(path)
    if patch != "10.0.14" or sha256(core.read_bytes()).hexdigest() != CORE:
        raise RuntimeError(f"unexpected CoreLib image {identity} {core}")
    expected = reference.stdout.splitlines()
    if len(expected) != 14 or not bytes.fromhex(body):
        raise RuntimeError("incomplete span reference")
    actual = subprocess.run([native, core, span, add], cwd=output, capture_output=True, timeout=120)
    (output / "native.txt").write_bytes(actual.stdout)
    (output / "checks.txt").write_bytes(actual.stderr)
    print(actual.stderr.decode("utf-8", errors="replace"), end="")
    actual.check_returncode()
    for number, (want, got) in enumerate(zip(expected, actual.stdout.splitlines(), strict=True), 1):
        if want != got:
            raise RuntimeError(f"row {number}: expected {want!r}, got {got!r}")
    print(f"PASS AsSpan {span} ({len(bytes.fromhex(body))} IL bytes), Add {add}, {len(expected)} rows")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if args.out:
        compare(args.native.resolve(), args.out.resolve())
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-list-span-") as directory:
            compare(args.native.resolve(), Path(directory) / "probe")


if __name__ == "__main__":
    main()
