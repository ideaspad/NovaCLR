"""Validate immutable static byte spans, including malformed IL in NovaCLR only."""
import argparse
from pathlib import Path
import os
import re
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parents[1]
PROJECT = """<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14</LangVersion>
    <DebugType>none</DebugType>
    <CheckForOverflowUnderflow>false</CheckForOverflowUnderflow>
  </PropertyGroup>
</Project>
"""


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def variants(image):
    # Four constructs the four-byte span then reads a single byte by ref.
    # Require a unique instruction sequence from this fixture's pinned compiler.
    token = rb".{3}\x0a"
    sequence = (rb"\x7f.{3}\x04\x1a\x73" + token +
                rb"\x0a\x12\x00\x02\x19\x5f\x28" + token + rb"\x47")
    offsets = list(re.finditer(sequence, image, re.S))
    require(len(offsets) == 1, "unexpected Four IL")
    start = offsets[0].start()

    def patch(at, data):
        pos = start + at
        return image[:pos] + data + image[pos + len(data):]

    yield "negative", patch(5, b"\x15"), b"static byte span outside field"
    yield "overrun", patch(5, b"\x1b"), b"static byte span outside field"
    # Replace newobj by a store through the original static address.
    yield "raw-write", patch(6, b"\x52\x16\x2a\x00\x00"), b"static data address"
    # Replace ldind.u1 with ldc.i4.0, stind.i1, ldc.i4.0, ret.
    yield "span-write", patch(22, b"\x16\x52\x16\x2a"), b"readonly byte address"
    constructor = bytes.fromhex("06 20 02 01 0f 01 08")
    require(image.count(constructor) == 1, "unexpected constructor blob")
    yield "wrong-pointer", image.replace(constructor, constructor[:-2] + b"\x05\x08"), None


def verify(args, out):
    def run(name, command, expected=0):
        env = {k: v for k, v in os.environ.items() if k.upper() not in ("PLATFORM", "LIB")}
        process = subprocess.run(command, cwd=out, capture_output=True, timeout=180, env=env)
        (out / (name + ".out")).write_bytes(process.stdout)
        (out / (name + ".err")).write_bytes(process.stderr)
        require(process.returncode == expected, (name, process.returncode, process.stderr[:350]))
        return process

    shutil.copyfile(HERE / "StaticByteSpan27.cs", out / "Cases.cs")
    shutil.copyfile(HERE / "oracle/Program.cs", out / "Program.cs")
    (out / "Priority.csproj").write_text(PROJECT, encoding="utf-8")
    run("build", ["dotnet", "build", "Priority.csproj", "-c", "Release", "--nologo",
                  "-m:1", "-p:NuGetAudit=false"])
    dll = out / "bin/Release/net10.0/Priority.dll"
    ref = run("reference", ["dotnet", "--fx-version", "10.0.14", dll])
    require(ref.stdout.strip() == b"10.0.14 9", "reference fixture count")
    cases = out / "cases.tsv"
    sample, = [line for line in cases.read_bytes().splitlines() if b"\tFour\t" in line]
    single = out / "four.tsv"
    single.write_bytes(sample + b"\n")
    mutations = list(variants(dll.read_bytes()))
    for tag, host in (("plain", args.plain.resolve()), ("traced", args.native.resolve())):
        trace = [out / f"{tag}.tsv"] if tag == "traced" else []
        valid = run(tag, [host, dll, cases, *trace])
        require(valid.stdout.count(b"PASS ") == 9 and b"methods=9 rows=45" in valid.stdout, tag)
        for label, data, message in mutations:
            altered = out / (label + ".dll")
            altered.write_bytes(data)
            result = run(tag + "-" + label, [host, altered, single], 1)
            require(len(re.findall(rb" status=[35]\r?$", result.stderr, re.M)) == 5 and
                    b"PASS " not in result.stdout and b"sentinel" not in result.stderr, label)
            if message:
                require(result.stderr.count(message) == 5, (label, result.stderr[:350]))
        require(run(tag + "-again", [host, dll, cases]).stdout == valid.stdout, tag + " recovery")
    print("Static byte spans: 9 methods, 45 inputs and 5 isolated mutations per host")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    options = parser.parse_args()
    if options.output:
        options.output.mkdir(parents=True)
        verify(options, options.output.resolve())
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-static-bytes-") as temp:
            verify(options, Path(temp))
