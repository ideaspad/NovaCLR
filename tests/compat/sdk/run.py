"""TASK-015/016. Check Stock.dll with a trusted Windows x64 installation or development package."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
PATCH = "10.0.14"
sys.path.insert(0, str(ROOT / "tools/sdk"))
sys.path.insert(0, str(HERE.parent / "bcl_audit"))
import local_sdk as sdk
from scalar_cases import framework


def reference(work):
    for project in ("Stock", "Reference"):
        folder = work / project
        folder.mkdir()
        for name in (project + ".csproj", "Inventory.cs" if project == "Stock" else "Program.cs"):
            shutil.copyfile(HERE / project / name, folder / name)
    executable = shutil.which("dotnet")
    sdk.require(executable, "need dotnet.exe on PATH")
    dotnet = Path(executable).resolve()
    runtime = dotnet.parent / "shared" / "Microsoft.NETCore.App" / PATCH
    dependencies = framework(runtime)
    for path in dependencies:
        print("Microsoft.NETCore.App", PATCH, path.name, "SHA256", sdk.digest(path.read_bytes()),
              flush=True)
    version = sdk.run(work, dotnet, "--version").strip()
    sdk.require(version.startswith("10."), "need .NET SDK 10")
    sdk.run(work, dotnet, "build", "Reference/Reference.csproj", "-c", "Release",
            "-p:NuGetAudit=false", "-p:Platform=AnyCPU", "--disable-build-servers", "-m:3")
    managed = work / "Reference/bin/Release/net10.0"
    rows = sdk.run(managed, dotnet, "exec", "--fx-version", PATCH, "Reference.dll")
    sdk.require(len(rows.splitlines()) == 17, "unexpected reference case count")
    stock = managed / "Stock.dll"
    print(f"Microsoft .NET SDK {version} Stock.dll SHA256 {sdk.digest(stock.read_bytes())}",
          flush=True)
    (work / "reference.txt").write_text(rows, encoding="ascii", newline="")
    return stock, *dependencies


def consume(prefix, work, assemblies, label):
    # The native host has only two installed inputs and its own C11 source.
    folder = work / label
    folder.mkdir()
    for name in (sdk.HEADER, sdk.LIB):
        path = folder / name
        path.parent.mkdir()
        shutil.copyfile(prefix / name, path)
        print(label, name, "SHA256", sdk.digest(path.read_bytes()), flush=True)
    shutil.copyfile(HERE / "consumer.c", folder / "consumer.c")
    sdk.run(folder, "cl", "/nologo", "/TC", "/std:c11", "/W4", "/WX", "/utf-8",
            "/MD", "/Iinclude", "consumer.c", "/Feconsumer.exe", "/link", "/machine:x64", sdk.LIB)
    isolated = folder / "run"
    isolated.mkdir()
    for path in (*assemblies, work / "reference.txt", folder / "consumer.exe"):
        shutil.copyfile(path, isolated / path.name)
    framework(isolated)
    system = os.environ["SystemRoot"]
    result = subprocess.run([isolated / "consumer.exe"], cwd=isolated, timeout=60,
                            env={"SystemRoot": system, "PATH": str(Path(system) / "System32")},
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (folder / "output.txt").write_bytes(result.stdout)
    print(result.stdout.decode("ascii", errors="replace"), end="", flush=True)
    result.check_returncode()
    sdk.require(result.stdout.splitlines()[-1:] ==
                [b"NovaCLR Stock OK scalar=16 batch=11 rejected_batches=5"], "incomplete host run")


def verify(args, work):
    sdk.toolchain()
    assemblies = reference(work)
    if args.install:
        consume(args.install, work, assemblies, "installed")
    if not args.package and not args.install:
        args.package = work / "package"
        command = [sys.executable, "-B", ROOT / "tools/sdk/local_sdk.py",
                   "build", args.package, "--version", "compat.stock"]
        output = subprocess.run(command, cwd=work, timeout=1800, check=True,
                                stdout=subprocess.PIPE).stdout.decode("ascii")
        print(output, end="", flush=True)
        args.sha256 = output.splitlines()[-1].removeprefix("manifest SHA256 ")
    if args.package:
        checked = work / "package-check"
        checked.mkdir()
        sdk.verify(args.package, args.sha256, checked)
        record = json.loads((args.package / "manifest.json").read_bytes())
        print("SDK base", record["base_commit"], "inputs", record["inputs_sha256"], flush=True)
        consume(args.package, work, assemblies, "packaged")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--install", type=Path, help="trusted CMake Release installation prefix")
    parser.add_argument("--package", type=Path, help="trusted self-built format 3 package")
    parser.add_argument("--sha256", help="separately recorded package manifest digest")
    parser.add_argument("--output", type=Path, help="retain evidence in a new external directory")
    args = parser.parse_args()
    if (args.package is None) != (args.sha256 is None):
        parser.error("--package and --sha256 must be supplied together")
    if args.package:
        args.package = args.package.absolute()
    parent = args.output.resolve().parent if args.output else Path(tempfile.gettempdir()).resolve()
    if parent.is_relative_to(ROOT):
        parser.error("use a work directory outside the checkout")
    if args.output:
        work = args.output.resolve()
        work.mkdir()
    else:
        work = Path(tempfile.mkdtemp(prefix="NCLR-Stock-", dir=parent))
    print("Work", work, flush=True)
    verify(args, work)
    if not args.output:
        sdk.require(work.resolve().parent == parent and not work.is_symlink(), "work path changed")
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
