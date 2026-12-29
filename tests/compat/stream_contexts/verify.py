"""Compare explicit collectible stream loads through the public scalar ABI."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


PROJECT = """<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14.0</LangVersion>
    <DebugType>none</DebugType>
    <EnableDefaultCompileItems>false</EnableDefaultCompileItems>
    <IncludeSourceRevisionInInformationalVersion>false</IncludeSourceRevisionInInformationalVersion>
    <PathMap>$(MSBuildProjectDirectory)=/_/stream_contexts</PathMap>
    <AssemblyName>{name}</AssemblyName>
    <OutputType>{output}</OutputType>
  </PropertyGroup>
  <ItemGroup>
    <Compile Include="Source.cs" />
    {resource}
  </ItemGroup>
</Project>
"""

INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
CASES = {
    "ReadInput": 7,
    "Basic": 1,
    "Position": 7,
    "Identity": 31,
    "SameBytes": 127,
    "DifferentBytes": 127,
    "Reuse": 15,
    "ByName": 7,
    "Resources": 15,
    "Unloading": 7,
    "Lifetime": 7,
    "NullSymbols": 7,
    "NullArguments": 7,
    "InvalidImage": 15,
    "EmptyInput": 15,
    "ClosedInput": 7,
    "AfterUnload": 15,
    "Snapshot": 15,
    "LocalSnapshot": 7,
    "ArrayArgument": 1,
    "ArrayReturn": 1,
    "OpenAcrossUnload": 15,
    "StreamOnly": 13,
    "Disposed": 29,
    "Churn": 31,
}


def run(folder, *command):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    env.update(DOTNET_CLI_UI_LANGUAGE="en", DOTNET_PROCESSOR_COUNT="1")
    result = subprocess.run(command, cwd=folder, env=env, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, encoding="utf-8", errors="replace", timeout=200)
    if result.returncode:
        raise RuntimeError(f"{command[0]} exited {result.returncode}\n{result.stdout}")
    return result.stdout.splitlines()


def build(directory, name, source, payload=None, *, version=None):
    directory.mkdir()
    resource = ""
    if payload is not None:
        (directory / "payload.bin").write_bytes(payload)
        resource = '<EmbeddedResource Include="payload.bin" LogicalName="Neutral.bin" />'
    project = PROJECT.format(name=name, output="Exe" if payload is None else "Library", resource=resource)
    (directory / "Input.csproj").write_text(project, encoding="utf-8", newline="\n")
    (directory / "Source.cs").write_text(source, encoding="utf-8", newline="\n")
    options = [f"-p:AssemblyVersion={version}"] if version else []
    run(directory, "dotnet", "build", "-c", "Release", "-m:1", "--nologo", "-p:NuGetAudit=false", *options)
    dll = directory / "bin/Release/net10.0" / f"{name}.dll"
    print(directory.name, dll.name, "SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    return dll


def array(data):
    # Emit ordinary newarr and stelem.i1 instructions, with no RVA helper or host handle.
    lines = [f"byte[] data = new byte[{len(data)}];"]
    lines.extend(f"data[{i}] = {value};" for i, value in enumerate(data) if value)
    lines.append("return data;")
    return "\n        ".join(lines)


def verify(work, native):
    source = "public static class Marker { }\n"
    a = build(work / "left", "StreamPayload", source, b"\x23\x98\xe4").read_bytes()
    b = build(work / "right", "StreamPayload", source, b"\x6a\x47\x9a").read_bytes()
    if a == b or not all(image.startswith(b"MZ") and len(image) <= 16384 for image in (a, b)):
        raise ValueError("invalid or indistinguishable payload assemblies")
    template = Path(__file__).with_name("Cases.cs").read_text(encoding="utf-8")
    caller = template.replace("/*LEFT*/", array(a)).replace("/*RIGHT*/", array(b))
    caller = caller.replace("/*PREFIXED*/", array(b"skip-this" + a))
    calls = [f'Write(nameof({name}), {name});' for name in CASES]
    caller = caller.replace("/*CASES*/", "\n        ".join(calls))
    dll = build(work / "caller", "StreamCases", caller)
    version, *rows = run(work, "dotnet", "--fx-version", "10.0.14", dll)
    print("Microsoft .NET", version, *rows, sep="\n", flush=True)
    expected = ["\t".join(["StreamCases", method, *(str(x ^ bits) for x in INPUTS)])
                for method, bits in CASES.items()]
    if version != "10.0.14" or rows != expected:
        raise ValueError("reference assertions failed before native execution")
    # The consumer receives only the caller and the five scalar inputs per method.
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="utf-8", newline="\n")
    shutil.copyfile(dll, work / dll.name)
    if native:
        result = run(work, native, dll.name, "cases.tsv")
        passes = [f"PASS StreamCases::{name} 5" for name in CASES]
        passes.append(f"NovaCLR priority methods={len(CASES)} rows={len(CASES) * len(INPUTS)} exceptions=0")
        if result != passes:
            raise RuntimeError(f"unexpected consumer output {result}")
        print(*result, sep="\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    options = parser.parse_args()
    if options.output:
        directory = options.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-streams-")).resolve()
    try:
        verify(directory, options.native.resolve(strict=True) if options.native else None)
    except BaseException:
        print("Retained inputs:", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
