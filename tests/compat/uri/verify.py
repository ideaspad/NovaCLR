"""Run the .NET 10 System.Uri oracle and an isolated native component."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--runtime", choices=["10.0.10", "10.0.14"])
    parser.add_argument("--output", type=Path, help="retain files in a new directory")
    args = parser.parse_args()
    if args.output:
        work = args.output.resolve()
        work.mkdir()
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-uri-")).resolve()
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    env["DOTNET_CLI_WORKLOAD_UPDATE_NOTIFY_DISABLE"] = "true"
    try:
        for source in ("Reference.csproj", "Program.cs"):
            shutil.copyfile(HERE / source, work / source)
        (work / "NuGet.Config").write_text(
            "<configuration><packageSources><clear /></packageSources></configuration>",
            encoding="utf-8")
        sdk = subprocess.check_output(["dotnet", "--version"], env=env, cwd=work,
                                      timeout=30, text=True).strip()
        if not sdk.startswith("10."):
            raise RuntimeError("Requires .NET 10 SDK")
        print("SDK", sdk, flush=True)
        subprocess.run(["dotnet", "build", "Reference.csproj", "-c", "Release", "-v:q",
                        "--configfile", "NuGet.Config", "--disable-build-servers", "-m:1"],
                       env=env, cwd=work, check=True, timeout=180)
        rows = work / "oracle.txt"
        command = ["dotnet", "exec"]
        if args.runtime:
            command.extend(["--fx-version", args.runtime])
        subprocess.run([*command, "bin/Release/net10.0/Reference.dll", rows],
                       env=env, cwd=work, check=True, timeout=45)
        print(rows.name, hashlib.sha256(rows.read_bytes()).hexdigest(), flush=True)
        if args.native:
            subprocess.run([args.native.resolve(), rows], cwd=work, check=True, timeout=45)
    except BaseException:
        print("Retained failed inputs:", work, file=sys.stderr)
        raise
    if not args.output:
        if work.parent != Path(tempfile.gettempdir()).resolve() or work.is_symlink():
            raise RuntimeError("Temporary directory changed")
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
