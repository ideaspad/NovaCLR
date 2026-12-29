"""Check rebased generic tuple calls against .NET 10. Run with --native PROGRAM --out NEW_DIR."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def verify(work: Path, native: Path | None) -> None:
    root = Path(__file__).resolve().parent
    env = {**os.environ, "Platform": "AnyCPU", "LIB": "", "DOTNET_CLI_UI_LANGUAGE": "en"}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=work, env=env, timeout=30, text=True)
    if not sdk.startswith("10."):
        raise RuntimeError("Use .NET 10 SDK")
    print("SDK", sdk.strip(), flush=True)
    projects = {
        "TupleRoot": {},
        "TupleShadow": {},
        "TupleMiddle": {"TupleRoot": "global"},
        "TupleBridge": {"TupleMiddle": "Mid", "TupleRoot": "End"},
        "TupleCaller": {"TupleBridge": "global", "TupleShadow": "Shadow", "TupleMiddle": "Mid", "TupleRoot": "End"},
    }
    for name, refs in projects.items():
        directory = work / name
        directory.mkdir()
        shutil.copyfile(root / (name + ".cs"), directory / (name + ".cs"))
        links = "".join(f'<ProjectReference Include="../{ref}/{ref}.csproj" Aliases="{alias}" />'
                        for ref, alias in refs.items())
        output = "Exe" if name == "TupleCaller" else "Library"
        (directory / (name + ".csproj")).write_text(
            f'<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><OutputType>{output}</OutputType>'
            '<TargetFramework>net10.0</TargetFramework><LangVersion>14.0</LangVersion>'
            '<TreatWarningsAsErrors>true</TreatWarningsAsErrors><DebugType>none</DebugType>'
            f'</PropertyGroup><ItemGroup>{links}</ItemGroup></Project>', encoding="utf-8")
    for name, label, flags in (("TupleCaller", "initial", []),
                               ("TupleBridge", "rebased", ["-p:DefineConstants=REBASED"])):
        subprocess.run(["dotnet", "build", work / name / (name + ".csproj"), "-c", "Release", "--nologo",
                        "--artifacts-path", work / label, "-maxcpucount:1", *flags],
                       cwd=work, env=env, check=True, timeout=120)
    run = work / "initial/bin/TupleCaller/release"
    shutil.copyfile(work / "rebased/bin/TupleBridge/release/TupleBridge.dll", run / "TupleBridge.dll")
    oracle = run / "oracle.txt"
    subprocess.run(["dotnet", run / "TupleCaller.dll", oracle], cwd=run, env=env, timeout=60, check=True)
    for file in sorted(run.glob("*.dll")):
        print(file.name, hashlib.sha256(file.read_bytes()).hexdigest(), flush=True)
    if native:
        subprocess.run([native], cwd=run, timeout=90, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--out", type=Path, help="retain the generated files under a new directory")
    args = parser.parse_args()
    native = args.native.resolve(strict=True) if args.native else None
    if args.out:
        target = args.out.resolve()
        target.mkdir(parents=True)
        verify(target, native)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-linked-tuples-") as directory:
            verify(Path(directory).resolve(), native)
