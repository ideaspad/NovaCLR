"""Replay independent .NET 10.0.14 field and initializer traces against NovaCLR."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent


def reference(work, source):
    env = {k: v for k, v in os.environ.items() if k.casefold() not in {"lib", "platform"}}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"

    def run(*args):
        return subprocess.check_output(args, cwd=work, env=env, timeout=300, encoding="utf-8")

    (work / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="utf-8")
    if run("dotnet", "--version").strip() != "10.0.403":
        raise RuntimeError("unexpected SDK")
    for name, previous in (("GuardStore", ""), ("GuardGuest", "GuardStore"), ("GuardOracle", "GuardGuest")):
        folder = work / name
        folder.mkdir()
        shutil.copyfile(source / (name + ".cs"), folder / (name + ".cs"))
        ref = f'<ItemGroup><ProjectReference Include="../{previous}/{previous}.csproj"/></ItemGroup>' if previous else ""
        kind = "Exe" if name == "GuardOracle" else "Library"
        (folder / (name + ".csproj")).write_text(f"""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14.0</LangVersion>
    <TreatWarningsAsErrors>true</TreatWarningsAsErrors>
    <EnableDefaultCompileItems>false</EnableDefaultCompileItems>
    <IncludeSourceRevisionInInformationalVersion>false</IncludeSourceRevisionInInformationalVersion>
    <Optimize>true</Optimize>
    <DebugType>none</DebugType>
    <Deterministic>true</Deterministic>
    <OutputType>{kind}</OutputType>
  </PropertyGroup>
  <ItemGroup><Compile Include="{name}.cs"/></ItemGroup>
  {ref}
</Project>
""", encoding="utf-8")
    subprocess.run(["dotnet", "build", "GuardOracle/GuardOracle.csproj", "-c", "Release", "--artifacts-path",
                    work, "--nologo", "-m:1", "-p:NuGetAudit=false"], cwd=work, env=env, timeout=300, check=True)
    folder = work / "bin/GuardOracle/release"
    for mode in ("imported", "local"):
        trace = run("dotnet", "--fx-version", "10.0.14", folder / "GuardOracle.dll", mode)
        rows = [line.split() for line in trace.splitlines()]
        if len(rows) != 43 or [row[1] for row in rows if row[3] != "0"] != ["Uncaught", "Uncaught"]:
            raise RuntimeError("incomplete initializer reference")
        (work / (mode + ".txt")).write_text(trace, encoding="utf-8")
    return folder


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--source", type=Path, default=HERE)
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="novaclr-guards-") as directory:
        work = Path(directory).resolve()
        fixtures = reference(work, options.source.resolve())
        subprocess.run([options.native.resolve(strict=True), fixtures / "GuardStore.dll",
                        fixtures / "GuardGuest.dll", work / "imported.txt", work / "local.txt"],
                       cwd=work, check=True, timeout=180)
