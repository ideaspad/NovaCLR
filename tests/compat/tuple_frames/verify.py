"""Compare real typed frames for generic value tuples against .NET 10."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def verify(work, native, frames, explicit):
    env = {**os.environ, "Platform": "AnyCPU", "LIB": "", "DOTNET_CLI_UI_LANGUAGE": "en"}
    root = Path(__file__).resolve().parent
    sdk = subprocess.check_output(["dotnet", "--version"], text=True, cwd=work, env=env, timeout=60).strip()
    if not sdk.startswith("10."):
        raise RuntimeError("Use .NET 10 SDK")
    print("SDK", sdk, flush=True)
    for name, refs in {"Leaf": [], "Shadow": [], "Relay": ["Leaf"], "Caller": ["Relay", "Leaf", "Shadow"]}.items():
        folder = work / name
        folder.mkdir()
        shutil.copyfile(root / (name + ".cs"), folder / (name + ".cs"))
        links = "".join(f'<ProjectReference Include="../{ref}/{ref}.csproj" Aliases="{alias}" />'
                        for ref in refs for alias in ["Shadow" if ref == "Shadow" else "global"])
        kind = "Exe" if name == "Caller" else "Library"
        (folder / (name + ".csproj")).write_text(
            f'<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><OutputType>{kind}</OutputType>'
            '<TargetFramework>net10.0</TargetFramework><LangVersion>14.0</LangVersion>'
            '<TreatWarningsAsErrors>true</TreatWarningsAsErrors><DebugType>none</DebugType>'
            f'</PropertyGroup><ItemGroup>{links}</ItemGroup></Project>', encoding="utf-8")
    for name, label, flags in [("Caller", "build", []), ("Leaf", "strict", ["-p:DefineConstants=STRICT"])]:
        subprocess.run(["dotnet", "build", work / name / (name + ".csproj"), "--nologo", "-c", "Release",
                        "--artifacts-path", work / label, "-maxcpucount:1", *flags], cwd=work, env=env,
                       timeout=180, check=True)
    good = work / "build/bin/Caller/release"
    bad = work / "alternate"
    shutil.copytree(good, bad)
    shutil.copyfile(work / "strict/bin/Leaf/release/Leaf.dll", bad / "Leaf.dll")
    for label, folder in [("normal", good), ("strict", bad)]:
        rows = subprocess.check_output(["dotnet", "Caller.dll"], cwd=folder, env=env, timeout=60,
                                       text=True).splitlines()
        (work / (label + ".txt")).write_text("\n".join(rows) + "\n", encoding="utf-8")
        if len(rows) != 37 or not rows[0].startswith("10."):
            raise RuntimeError("incomplete oracle")
        print(rows[0], *rows[2:], sep="\n", flush=True)
        core = Path(rows[1])
        runtime = core.with_name("System.Runtime.dll")
        for file in [*sorted(folder.glob("*.dll")), runtime, core]:
            print(file.name, hashlib.sha256(file.read_bytes()).hexdigest(), flush=True)
        accepted, unsupported = rows[2:23], rows[23:-3]
        rejected = {line.split()[0] for line in rows[2:] if line.endswith(" rejected")}
        strict = {"Direct", "Forward", "Wide", "Reuse", "Single", "Mixed", "Chain",
                  "LowHigh", "HighLow", "LeftNested", "RightNested", "BothNested", "NestedRewrite", "TwoOwners"}
        if rejected != (strict if label == "strict" else set()):
            raise RuntimeError("unexpected .NET rejection")
        for line in rows[2:]:
            if not line.endswith(" rejected") and len(line.split()) != 11:
                raise RuntimeError("missing .NET input")
        if frames and label == "normal":
            subprocess.run([frames], cwd=folder, timeout=120, check=True)
        if native:
            expected = accepted + [row.split()[0] + " rejected" for row in unsupported] + [accepted[1]]
            cases = [(label, [], expected), (label, [runtime, core], expected)]
            if label == "normal":
                absent = [row.split()[0] + " rejected" for row in rows[2:-3]]
                cases.append(("missing", [], absent + expected))
                if explicit:
                    cases.append(("explicit", [runtime, core], [row.split()[0] + " rejected" for row in rows[-3:]] + rows[-3:]))
            for mode, frameworks, want in cases:
                actual = subprocess.check_output([native, mode, *frameworks], cwd=folder, text=True,
                                                 timeout=180).splitlines()
                if actual != want:
                    raise RuntimeError((want, actual))
                print(mode, "registered" if frameworks else "offline", "matched", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    choice = parser.add_mutually_exclusive_group(required=True)
    choice.add_argument("--reference-only", action="store_true")
    choice.add_argument("--native", type=Path)
    parser.add_argument("--frames", type=Path)
    parser.add_argument("--explicit", action="store_true", help="test explicit GenericInst slots as well")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if (args.frames or args.explicit) and args.reference_only:
        parser.error("--frames and --explicit require --native")
    program = args.native.resolve(strict=True) if args.native else None
    frames = args.frames.resolve(strict=True) if args.frames else None
    if args.out:
        directory = args.out.resolve()
        directory.mkdir(parents=True)
        verify(directory, program, frames, args.explicit)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-tuple-frames-") as directory:
            verify(Path(directory).resolve(), program, frames, args.explicit)
