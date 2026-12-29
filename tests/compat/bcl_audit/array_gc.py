"""Verify TASK-035/036 evaluation-stack array lifetime across GC.Collect.

Python 3.11+, SDK 10.0.403, Microsoft.NETCore.App 10.0.14, x64 Windows.
python -B tests/compat/bcl_audit/array_gc.py --hosts HOSTS --out NEW
Exit 0 only when both NovaCLR hosts match the Microsoft oracle.
The new directory retains the patched DLL, IL, cases and full host logs.
"""

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import sys


PROJECT = """<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14</LangVersion>
    <EnableDefaultCompileItems>false</EnableDefaultCompileItems>
    <DebugType>none</DebugType>
    <TreatWarningsAsErrors>true</TreatWarningsAsErrors>
    {output}
  </PropertyGroup>
  <ItemGroup><Compile Include="{name}.cs" /></ItemGroup>
</Project>
"""

# Preserve the compiler's exact array TypeRefs and the parameterless GC.Collect
# MemberRef. Ordinary C# would spill the array to a local across the call.
FIXTURE = """public static class StackArrays
{
    public static void Sweep() => System.GC.Collect();
    public static int UIntControl(int x) => new uint[(x & 7) + 1].GetType().GetHashCode();
    public static int SByteControl(int x) => new sbyte[(x & 7) + 1].GetType().GetHashCode();
    public static int UIntCollect(int x) => new uint[(x & 7) + 1].GetType().GetHashCode();
    public static int SByteCollect(int x) => new sbyte[(x & 7) + 1].GetType().GetHashCode();
    public static int IntCollect(int x) => new int[(x & 7) + 1].GetType().GetHashCode();
}
"""

ORACLE = r"""using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;

if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var bytes = File.ReadAllBytes(args[0]);
using var pe = new PEReader(new MemoryStream(bytes));
var md = pe.GetMetadataReader();
var methods = md.MethodDefinitions.Select(h => md.GetMethodDefinition(h))
                .ToDictionary(m => md.GetString(m.Name));
byte[] IL(string name) => pe.GetMethodBody(methods[name].RelativeVirtualAddress).GetILBytes();
var sweep = IL("Sweep");
if (sweep.Length != 6 || sweep[0] != 0x28 || sweep[5] != 0x2a)
    throw new InvalidOperationException("Review GC.Collect call");
string[] names = ["UIntControl", "SByteControl", "UIntCollect", "SByteCollect", "IntCollect"];
using var log = new StreamWriter("il.tsv");
foreach (var name in names)
{
    var rva = methods[name].RelativeVirtualAddress;
    var section = pe.PEHeaders.SectionHeaders.Single(s =>
        rva >= s.VirtualAddress && rva - s.VirtualAddress < s.SizeOfRawData);
    int offset = section.PointerToRawData + rva - section.VirtualAddress;
    var il = IL(name);
    // Tiny body, ending in newarr <TypeRef>, call GetType, callvirt GetHashCode, ret.
    if (il.Length < 16 || bytes[offset] != (il.Length << 2 | 2) ||
        il[^16] != 0x8d || il[^11] != 0x28 || il[^6] != 0x6f || il[^1] != 0x2a)
        throw new InvalidOperationException($"Review {name} IL: {Convert.ToHexString(il)}");
    var body = bytes.AsSpan(offset + 1, il.Length);
    var tail = body[^11..];
    tail.Clear(); // nop padding preserves method boundaries and the tiny header
    if (name.EndsWith("Collect", StringComparison.Ordinal))
        sweep.AsSpan(0, 5).CopyTo(tail[^8..]);
    tail[^3] = 0x8e; // ldlen
    tail[^2] = 0x69; // conv.i4
    tail[^1] = 0x2a;
    log.WriteLine($"{name}\t{rva:X8}\t{Convert.ToHexString(body)}");
}
File.WriteAllBytes("Arrays.dll", bytes);
var type = Assembly.Load(bytes).GetType("StackArrays", true);
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
foreach (var name in names)
{
    var call = type.GetMethod(name).CreateDelegate<Func<int, int>>();
    Console.WriteLine($"StackArrays\t{name}\t{string.Join('\t', Array.ConvertAll(inputs, call.Invoke))}");
}
"""

METHODS = ("UIntControl", "SByteControl", "UIntCollect", "SByteCollect", "IntCollect")


def verify(hosts, work):
    work.mkdir(parents=True)
    env = dict(os.environ, TEMP=str(work), TMP=str(work))
    env.pop("PLATFORM", None)

    def run(label, *command, check=True):
        result = subprocess.run(command, cwd=work, env=env, capture_output=True, timeout=240)
        log = work / (label + ".log")
        log.write_bytes(result.stdout + result.stderr)
        if check and (result.returncode or result.stderr.strip()):
            raise RuntimeError(f"{label} failed, see {log}")
        return result

    if run("sdk", "dotnet", "--version").stdout.strip() != b"10.0.403":
        raise RuntimeError("SDK 10.0.403 required")
    for name, source in (("Template", FIXTURE), ("Oracle", ORACLE)):
        output = "<OutputType>Exe</OutputType>" if name == "Oracle" else ""
        (work / (name + ".cs")).write_text(source, encoding="utf8")
        project = PROJECT.format(name=name, output=output)
        (work / (name + ".csproj")).write_text(project, encoding="utf8")
        run("build-" + name, "dotnet", "build", name + ".csproj", "-c", "Release",
            "--artifacts-path", work / "artifacts", "-p:NuGetAudit=false", "-m:1", "--nologo")
    binaries = work / "artifacts/bin"
    rows = run("reference", "dotnet", "--fx-version", "10.0.14", binaries / "Oracle/release/Oracle.dll",
               binaries / "Template/release/Template.dll").stdout
    expected = [f"StackArrays\t{name}\t1\t2\t8\t1\t8" for name in METHODS]
    if rows.decode().splitlines() != expected:
        raise ValueError("Unexpected reference coverage or lengths")
    (work / "cases.tsv").write_bytes(rows)
    print("Arrays.dll SHA256", hashlib.sha256((work / "Arrays.dll").read_bytes()).hexdigest())
    passed = [f"PASS StackArrays::{name} 5" for name in METHODS]
    passed.append("NovaCLR priority methods=5 rows=25 exceptions=0")
    success = True
    for host in ("priority_plain", "bcl_audit_host"):
        result = run(host, hosts / (host + ".exe"), "Arrays.dll", "cases.tsv", check=False)
        print(host, result.stdout.decode().strip())
        if result.returncode or result.stderr.strip() or result.stdout.decode().splitlines() != passed:
            success = False
            print(f"Mismatch, see {work / (host + '.log')}", file=sys.stderr)
    return int(not success)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True, help="priority_plain and bcl_audit_host directory")
    parser.add_argument("--out", type=Path, required=True, help="new folder for sources, DLL and evidence")
    args = parser.parse_args()
    sys.exit(verify(args.hosts.resolve(), args.out.resolve()))
