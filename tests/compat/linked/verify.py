"""Run independent .NET 10 references before the NovaCLR linked test."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent


def verify(native: Path | None):
    with tempfile.TemporaryDirectory(prefix="novaclr-linked-") as folder:
        work = Path(folder)

        def run(*args):
            env = {**os.environ, "DOTNET_CLI_UI_LANGUAGE": "en", "DOTNET_PROCESSOR_COUNT": "1"}
            env.pop("PLATFORM" if os.name == "nt" else "Platform", None)
            result = subprocess.run(args, cwd=work, env=env, timeout=180, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
            if result.returncode:
                raise RuntimeError(f"{Path(args[0]).name} exited {result.returncode}\n{result.stdout}")
            return result.stdout.strip()

        sdk = run("dotnet", "--version")
        if not sdk.startswith("10."):
            raise RuntimeError("Requires SDK 10")
        run("dotnet", "build", HERE / "Oracle/Oracle.csproj", "-c", "Release",
            "--artifacts-path", work / "main", "--nologo", "-p:NuGetAudit=false")
        run("dotnet", "build", HERE / "Leaf/Leaf.csproj", "-c", "Release",
            "--artifacts-path", work / "other", "--nologo", "-p:NuGetAudit=false",
            "-p:AlternativeLeaf=true")
        run("dotnet", "build", HERE / "ModuleTarget/ModuleTarget.csproj", "-c", "Release",
            "--artifacts-path", work / "failing", "--nologo", "-p:NuGetAudit=false", "-p:FailModule=true")
        original = work / "main/bin/Oracle/release"
        variant = work / "variant"
        shutil.copytree(original, variant)
        shutil.copyfile(work / "other/bin/Leaf/release/Leaf.dll", variant / "Leaf.dll")
        failed = work / "module-failure"
        shutil.copytree(original, failed)
        shutil.copyfile(work / "failing/bin/ModuleTarget/release/ModuleTarget.dll", failed / "ModuleTarget.dll")
        for dll in (original / "Root.dll", original / "Middle.dll", original / "Leaf.dll",
                    variant / "Leaf.dll", original / "ModuleCaller.dll", original / "ModuleTarget.dll",
                    failed / "ModuleTarget.dll"):
            print(dll.parent.name, dll.name, hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
        primary = run("dotnet", original / "Oracle.dll").splitlines()
        alternate = run("dotnet", variant / "Oracle.dll", "alternative").splitlines()
        initialization = run("dotnet", original / "Oracle.dll", "initialization").splitlines()
        if initialization[:5] != primary[:5] or len(initialization[5:]) != 9:
            raise RuntimeError(f"Unexpected initializer output {initialization}")
        print("\n".join(initialization[5:]), flush=True)
        for directory, mode, count in [(original, "fields", 6), (original, "modules", 5), (failed, "modules", 5)]:
            records = run("dotnet", directory / "Oracle.dll", mode).splitlines()
            if len(records) != count:
                raise RuntimeError(f"Unexpected {mode} output {records}")
            print("\n".join(records), flush=True)
            (directory / f"{mode}.txt").write_text("\n".join(records) + "\n", encoding="utf-8")
        (original / "initialization.txt").write_text("\n".join(initialization[5:]) + "\n", encoding="utf-8")
        if not primary[0].startswith("10.") or primary[:4] != alternate[:4] or primary[4] == alternate[4]:
            raise RuntimeError("Expected same runtime, edges and callers, but different leaf MVIDs")
        if len(primary[5:]) != 221 or sum(" overflow " in line for line in primary[5:]) != 101:
            raise RuntimeError("Unexpected original reference coverage")
        if alternate[5:] != ["Root Evaluate 4 0 missing 0", "Root Builtin -4 0 ok 11"]:
            raise RuntimeError(f"Unexpected alternative binding {alternate[5:]}")
        for directory, lines in [(original, primary), (variant, alternate)]:
            (directory / "expected.txt").write_text("\n".join(lines[1:]) + "\n", encoding="utf-8")
            platform = run("dotnet", directory / "Oracle.dll", "platform").splitlines()
            if (len(platform) != 28 or sum(" overflow " in line for line in platform) != 1
                    or sum(" range " in line for line in platform) != 5):
                raise RuntimeError(f"Unexpected platform calls {platform}")
            print(f"platform {directory.name}", platform[:4], platform[-2:], flush=True)
            (directory / "platform.txt").write_text("\n".join(platform) + "\n", encoding="utf-8")
            records = run("dotnet", directory / "Oracle.dll", "generic").splitlines()
            if len(records) != 66 or not records[-1].startswith("initialized "):
                raise RuntimeError(f"Unexpected generic calls {records}")
            print(f"generic {directory.name}", records[:5], records[-1], flush=True)
            (directory / "generic.txt").write_text("\n".join(records) + "\n", encoding="utf-8")
            multiple = run("dotnet", directory / "Oracle.dll", "multiple").splitlines()
            if len(multiple) != 117:
                raise RuntimeError(f"Unexpected multiple generic calls {multiple}")
            print(f"multiple {directory.name}", multiple[:6], flush=True)
            (directory / "multiple.txt").write_text("\n".join(multiple) + "\n", encoding="utf-8")
        print(f"Microsoft .NET {primary[0]} SDK {sdk} original=221 alternative=2 platform=26+26", flush=True)
        if native:
            print(run(native, original, variant, failed))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    args = parser.parse_args()
    verify(args.native.resolve(strict=True) if args.native else None)
