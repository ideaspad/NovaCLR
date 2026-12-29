"""Compare declaration closure with .NET 10.0.14. No claim of original IL execution.

In x64 Developer PowerShell after an MSVC Release build, supply --build,
--runtime (Microsoft.NETCore.App/10.0.14) and an unused --out directory.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, PROJECT, digest
from external_cases import build
from list_add import COLLECTIONS
from migration import ROOT, require

CS = r"""
using System;
using System.Collections.Generic;
using System.Reflection;

public static class Sites {
    public static void Narrow(List<int> list, int item) => list.Add(item);
    public static void Wide(List<long> list, long item) => list.Add(item);
    public static void Pair(Dictionary<int, long> map, int key, long item) => map.Add(key, item);
    public static int Count(List<uint> list) => list.Count;
    public static int Ensure(List<int> list, int minimum) => list.EnsureCapacity(minimum);
    public static List<long> ConvertItems(List<int> list, Converter<int,long> converter)
        => list.ConvertAll(converter);
    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        Console.WriteLine(Convert.ToHexString(typeof(Sites).Module.ModuleVersionId.ToByteArray()));
        Console.WriteLine(Convert.ToHexString(typeof(object).Module.ModuleVersionId.ToByteArray()));
        foreach (var name in new[] {"Narrow", "Wide", "Pair", "Count", "ConvertItems", "Ensure"}) {
            var site = typeof(Sites).GetMethod(name);
            var il = site.GetMethodBody().GetILAsByteArray();
            int pc = site.GetParameters().Length;
            if (il.Length != pc + 6 || il[pc] != 0x6f || il[pc+5] != 0x2a) throw new Exception(name);
            int token = BitConverter.ToInt32(il, pc+1);
            var method = (MethodInfo)site.Module.ResolveMethod(token);
            var owner = method.DeclaringType;
            if (method.Module != typeof(object).Module || method.IsStatic ||
                owner != site.GetParameters()[0].ParameterType || method.ContainsGenericParameters)
                throw new Exception(name);
            Console.WriteLine($"{name} {token} {owner.MetadataToken} {method.MetadataToken}");
        }
    }
}
"""


def verify(build_dir, runtime, out):
    out.mkdir(parents=True)
    expected = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    require(all(digest(runtime / name) == value for name, value in expected.items()), "runtime drift")
    project = "<OutputType>Exe</OutputType><OutputPath>bin/Release/</OutputPath>" + PROJECT
    caller = build(out / "caller", "CollectionInstances", CS, project)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, timeout=60, check=True)
    require(digest(Path(oracle.stderr.decode().strip())) == CORE, "wrong CoreLib")
    sites = out / "sites.tsv"
    sites.write_bytes(oracle.stdout)
    source = Path(__file__).with_suffix(".cpp")
    subprocess.run(["cl", "/nologo", "/EHsc", "/MD", "/O2", "/DNDEBUG", "/std:c++17", "/W4", "/WX",
                    "/utf-8", "/I" + str(ROOT / "src"), "/I" + str(ROOT / "docs/contracts"),
                    source, build_dir / "novaclr.lib"],
                   cwd=out, check=True, timeout=240)
    subprocess.run([out / "collection_instances.exe", sites, caller, runtime / "System.Private.CoreLib.dll",
                    runtime / "System.Collections.dll", runtime / "System.Runtime.dll"], check=True, timeout=120)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("build", "runtime", "out"):
        parser.add_argument("--" + option, required=True, type=Path)
    args = parser.parse_args()
    verify(args.build.resolve(), args.runtime.resolve(), args.out.resolve())
