"""TASK-031: compare nested IntReadSpan reads and List backing identity with .NET 10."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def compare(native, output):
    output.mkdir(parents=True, exist_ok=False)
    (output / "global.json").write_text(
        '{"sdk":{"version":"10.0.403","rollForward":"disable"}}\n', encoding="utf-8")
    (output / "SpanProbe.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup>'
        '<TargetFramework>net10.0</TargetFramework><OutputType>Exe</OutputType>'
        '<LangVersion>14</LangVersion><NuGetAudit>false</NuGetAudit>'
        '</PropertyGroup></Project>\n', encoding="utf-8")
    (output / "Program.cs").write_bytes(Path(__file__).with_name("IntSpanProbe.cs.in").read_bytes())
    env = dict(os.environ, DOTNET_NOLOGO="1", DOTNET_CLI_TELEMETRY_OPTOUT="1")
    subprocess.run(["dotnet", "build", "-c", "Release", "--disable-build-servers"],
                   cwd=output, env=env, check=True, timeout=240)
    reference = subprocess.run(["dotnet", "bin/Release/net10.0/SpanProbe.dll"],
                               cwd=output, env=env, capture_output=True, timeout=60, check=True)
    (output / "reference.txt").write_bytes(reference.stdout)
    if reference.stderr.strip() != b"10.0.14":
        raise RuntimeError(f"unexpected runtime or diagnostic {reference.stderr!r}")
    actual = subprocess.run([native], cwd=output, env=env, capture_output=True, timeout=60)
    (output / "native.txt").write_bytes(actual.stdout)
    (output / "native.err").write_bytes(actual.stderr)
    actual.check_returncode()
    expected = reference.stdout.splitlines()
    if len(expected) != 222 or actual.stderr:
        raise RuntimeError(f"reference rows {len(expected)}, native stderr {actual.stderr!r}")
    for i, (want, got) in enumerate(zip(expected, actual.stdout.splitlines(), strict=True), 1):
        if want != got:
            raise RuntimeError(f"row {i}: expected {want!r}, got {got!r}")
    print("TASK-031 int span: 216 slice cases and 6 capacity transitions matched .NET 10.0.14")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if args.out:
        compare(args.native.resolve(), args.out.resolve())
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-int-span-") as directory:
            compare(args.native.resolve(), Path(directory) / "probe")


if __name__ == "__main__":
    main()
