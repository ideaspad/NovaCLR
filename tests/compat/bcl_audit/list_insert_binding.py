"""Compare bound List<Int32> insertion against the installed Windows x64 CLR.

In an x64 VS developer shell, run with --build DIR (novaclr.lib),
--runtime DIR (10.0.14), and --out NEW. For a frozen companion library,
--base DIR selects the matching tree for unmodified headers and --support DIR
selects the matching runtime_helper.cpp and its companion headers.
"""

import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
PATCH = "10.0.14"
CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
PROJECT = """<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net10.0</TargetFramework>
    <OutputType>Exe</OutputType>
    <LangVersion>14</LangVersion>
    <NuGetAudit>false</NuGetAudit>
  </PropertyGroup>
</Project>
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "build", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--base", type=Path, default=ROOT)
    parser.add_argument("--support", type=Path, default=ROOT)
    args = parser.parse_args()
    out = args.out.resolve()
    base = args.base.resolve()
    support = args.support.resolve()
    lib = args.build.resolve() / "novaclr.lib"
    fx = args.runtime.resolve()
    core = fx / "System.Private.CoreLib.dll"
    if hashlib.sha256(core.read_bytes()).hexdigest() != CORE:
        raise ValueError("unexpected CoreLib image")
    out.mkdir(parents=True)
    oracle = out / "oracle"
    oracle.mkdir()
    if subprocess.check_output(["dotnet", "--version"], cwd=out, text=True).strip() != "10.0.403":
        raise ValueError("expected SDK 10.0.403")
    project = oracle / "Oracle.csproj"
    project.write_text(PROJECT, encoding="utf-8")
    shutil.copyfile(HERE / "ListInsertOracle.cs", oracle / "ListInsertOracle.cs")
    subprocess.run(["dotnet", "build", project, "-c", "Release", "--nologo"],
                   cwd=out, check=True, timeout=240)
    caller = oracle / "bin/Release/net10.0/Oracle.dll"
    trace = out / "oracle.txt"
    with trace.open("wb") as stream:
        run = subprocess.run(["dotnet", "exec", "--fx-version", PATCH, caller],
                             cwd=out, stdout=stream, stderr=subprocess.PIPE, check=True, timeout=60)
        if hashlib.sha256(Path(run.stderr.decode().strip()).read_bytes()).hexdigest() != CORE:
            raise ValueError("oracle used a different CoreLib")
    if len(trace.read_bytes().splitlines()) != 986:
        raise ValueError("incomplete List insertion oracle")
    exe = out / "check.exe"
    subprocess.run(["cl", "/nologo", "/std:c++17", "/EHsc", "/MD", "/utf-8", "/O2", "/bigobj", "/W4", "/WX",
                    "/I" + str(ROOT / "src"), "/I" + str(support / "src"), "/I" + str(base / "src"),
                    "/I" + str(base / "docs/contracts"),
                    HERE / "list_insert_binding.cpp", ROOT / "src/vm/typed/linked_list_item.cpp",
                    support / "src/vm/typed/runtime_helper.cpp", lib,
                    "/Fe:" + str(exe)], cwd=out, check=True, timeout=300)
    result = subprocess.run([exe, trace, core],
                            cwd=out, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180)
    (out / "check.log").write_bytes(result.stdout)
    print(result.stdout.decode("utf-8", errors="replace"), end="")
    result.check_returncode()


if __name__ == "__main__":
    main()
