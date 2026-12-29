"""Build an isolated DLL, embed its bytes in CIL and compare two independent hosts."""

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
    <PathMap>$(MSBuildProjectDirectory)=/_/assembly_bytes</PathMap>
    <OutputType>{output}</OutputType>
  </PropertyGroup>
  <ItemGroup><Compile Include="Source.cs" /></ItemGroup>
</Project>
"""

CALLER = r"""using System;
using System.Linq;
using System.Reflection;
using System.Runtime.Loader;

public static class ByteCases
{
    private static int trace;

    private static void First(object sender, AssemblyLoadEventArgs args)
    {
        if (sender == null || args.LoadedAssembly.FullName !=
            "Isolated, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null") trace = -100;
        trace = trace * 10 + 1;
        AppDomain.CurrentDomain.AssemblyLoad -= new AssemblyLoadEventHandler(Second);
    }

    private static void Second(object sender, AssemblyLoadEventArgs args)
    {
        trace = trace * 10 + 2;
    }

    private static void Broken(object sender, AssemblyLoadEventArgs args)
    {
        trace = trace * 10 + 3;
        throw new InvalidOperationException();
    }

    public static int AssemblyBytes(int x)
    {
        // One array built by managed instructions, not a host-injected handle.
        /*ARRAY*/
        var domain = AppDomain.CurrentDomain;
        var previousImages = domain.GetAssemblies();
        var contexts = AssemblyLoadContext.All;
        var firstHandler = new AssemblyLoadEventHandler(First);
        var secondHandler = new AssemblyLoadEventHandler(Second);
        var brokenHandler = new AssemblyLoadEventHandler(Broken);
        trace = 0;
        domain.AssemblyLoad += firstHandler;
        domain.AssemblyLoad += secondHandler;
        var a = Assembly.Load(data);
        var b = domain.Load(data, null);
        domain.AssemblyLoad -= firstHandler;
        domain.AssemblyLoad += brokenHandler;
        domain.AssemblyLoad += secondHandler;
        var c = Assembly.Load(data, null);
        domain.AssemblyLoad -= brokenHandler;
        domain.AssemblyLoad -= secondHandler;
        var d = AppDomain.CurrentDomain.Load(data);
        if (trace != 1213) return -111;
        if (a == b || a == c || a == d || b == c || b == d || c == d) return -101;
        if (a == Assembly.GetExecutingAssembly()) return -102;
        data[0] = 0;
        if (a.FullName != "Isolated, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null") return -103;
        if (b.FullName != a.FullName || c.FullName != a.FullName || d.FullName != a.FullName) return -104;
        if (a.Location != "" || b.IsDynamic || a.IsCollectible) return -105;
        var first = AssemblyLoadContext.GetLoadContext(a);
        var second = AssemblyLoadContext.GetLoadContext(b);
        if (first == second || first == AssemblyLoadContext.Default || second.IsCollectible) return -106;
        if (first.Name != "Assembly.Load(byte[], ...)") return -107;
        if (!contexts.Contains(first) || !contexts.Contains(second)) return -112;
        var members = first.Assemblies.ToArray();
        if (members.Length != 1 || members[0] != a || first.Assemblies.Contains(b)) return -113;
        for (int i = 0; i < previousImages.Length; ++i)
            if (previousImages[i] == a || previousImages[i] == b) return -114;
        var currentImages = domain.GetAssemblies();
        int found = 0;
        for (int i = 0; i < currentImages.Length; ++i)
            if (currentImages[i] == a || currentImages[i] == b || currentImages[i] == c || currentImages[i] == d)
                ++found;
        if (found != 4) return -115;
        var previous = AssemblyLoadContext.CurrentContextualReflectionContext;
        var scope = AssemblyLoadContext.EnterContextualReflection(b);
        if (AssemblyLoadContext.CurrentContextualReflectionContext != second) return -108;
        scope.Dispose();
        if (AssemblyLoadContext.CurrentContextualReflectionContext != previous) return -109;
        try { first.Unload(); }
        catch (InvalidOperationException) { return x ^ 19; }
        return -110;
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
        Console.WriteLine("ByteCases\tAssemblyBytes\t" + string.Join("\t", Array.ConvertAll(inputs, AssemblyBytes)));
    }
}
"""


def run(folder, *args):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    env.update(DOTNET_CLI_UI_LANGUAGE="en", DOTNET_PROCESSOR_COUNT="1")
    result = subprocess.run(args, cwd=folder, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            encoding="utf-8", errors="replace", timeout=180)
    if result.returncode:
        raise RuntimeError(f"{args[0]} exited {result.returncode}\n{result.stdout}")
    return result.stdout.splitlines()


def build(work, name, source, output):
    folder = work / name
    folder.mkdir()
    (folder / f"{name}.csproj").write_text(PROJECT.format(output=output), encoding="utf-8", newline="\n")
    (folder / "Source.cs").write_text(source, encoding="utf-8", newline="\n")
    run(folder, "dotnet", "build", "-c", "Release", "-m:1", "--nologo", "-p:NuGetAudit=false")
    dll = folder / "bin/Release/net10.0" / f"{name}.dll"
    print(name, "SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    return dll


def verify(work, native):
    leaf = build(work, "Isolated", "public static class Leaf { public static int Echo(int x) => x; }\n",
                 "Library").read_bytes()
    if not leaf.startswith(b"MZ") or len(leaf) > 16384:
        raise ValueError("unexpected leaf image")
    lines = [f"byte[] data = new byte[{len(leaf)}];"]
    lines.extend(f"data[{i}] = {value};" for i, value in enumerate(leaf) if value)
    caller = build(work, "ByteHost", CALLER.replace("/*ARRAY*/", "\n        ".join(lines)), "Exe")
    version, row = run(work, "dotnet", "--fx-version", "10.0.14", caller)
    if version != "10.0.14" or row != "ByteCases\tAssemblyBytes\t19\t18\t-20\t-2147483629\t2147483628":
        raise ValueError(f"reference did not complete all checks: {version} {row}")
    print("Microsoft .NET", version, "leaf bytes", len(leaf), row, flush=True)
    if native:
        (work / "cases.tsv").write_text(row + "\n", encoding="utf-8", newline="\n")
        # Deliberately separate the consumer from the leaf build. The only
        # input to the public ABI is the caller and its scalar arguments.
        shutil.copyfile(caller, work / "ByteHost.dll")
        result = run(work, native, "ByteHost.dll", "cases.tsv")
        if result != ["PASS ByteCases::AssemblyBytes 5", "NovaCLR priority methods=1 rows=5 exceptions=0"]:
            raise RuntimeError(f"unexpected native output {result}")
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
        directory = Path(tempfile.mkdtemp(prefix="novaclr-bytes-")).resolve()
    try:
        verify(directory, options.native.resolve(strict=True) if options.native else None)
    except BaseException:
        print("Retained inputs:", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
