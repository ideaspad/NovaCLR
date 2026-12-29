"""Build a real System.Linq closure and replay missing images in linq_closure.cpp.

Compile the companion with MSVC x64 /std:c++17 /EHsc /MD /I src /I docs/contracts
and the matching Release novaclr.lib. Run this script with --runtime FX --out NEW
and --host EXE. A build, reference, image identity or host mismatch exits nonzero.
"""
import argparse
import csv
import hashlib
import json
from pathlib import Path

from external_cases import build
from migration import EVIDENCE, require
from sum_cases import INPUTS, run


CALLER = """
public static class Query
{
    public static int Direct(int x)
    {
        int[] items = new int[3];
        items[0] = x / 2;
        items[1] = x / 3;
        items[2] = 73;
        return System.Linq.Enumerable.Sum(items);
    }

    public static int Through(int x) => Gate.Step(Direct(x));
}
"""

REFERENCE = """
using System;
using System.Collections.Generic;
using System.Reflection;
using System.Buffers.Binary;

if (Environment.Version.ToString() != "10.0.14") throw new Exception("runtime");
var entry = typeof(Query).GetMethod(nameof(Query.Direct))!;
var il = entry.GetMethodBody()!.GetILAsByteArray()!;
if (il[^6] != 0x28 || il[^1] != 0x2a) throw new Exception("expected final direct call");
int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(il.Length - 5));
var method = entry.Module.ResolveMethod(token)!;
if (method.DeclaringType != typeof(System.Linq.Enumerable) || method.Name != "Sum" ||
    method.GetParameters()[0].ParameterType != typeof(IEnumerable<int>))
    throw new Exception("wrong overload");
Console.WriteLine($"{token:X8} {method.MetadataToken:X8} " + Convert.ToHexString(method.Module.ModuleVersionId.ToByteArray()));
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
Console.WriteLine(string.Join(" ", Array.ConvertAll(inputs, Query.Direct)));
Console.WriteLine(string.Join(" ", Array.ConvertAll(inputs, Query.Through)));
var seen = new HashSet<string>();
var queue = new Queue<Assembly>();
queue.Enqueue(typeof(Query).Assembly);
while (queue.TryDequeue(out var assembly))
{
    if (!seen.Add(assembly.FullName!)) continue;
    Console.WriteLine(assembly.Location);
    foreach (var name in assembly.GetReferencedAssemblies())
    {
        var dependency = Assembly.Load(name);
        if (dependency.FullName != name.FullName) throw new Exception(name.FullName);
        queue.Enqueue(dependency);
    }
}
"""


def prepare(out, runtime):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": "10.0.403", "rollForward": "disable"}}),
                                     encoding="ascii")
    props = "<LangVersion>14</LangVersion><PlatformTarget>AnyCPU</PlatformTarget></PropertyGroup>"
    gate = build(out / "gate", "Gate", "public static class Gate { public static int Step(int x) => x + 11; }",
                 props)
    caller = build(out / "caller", "Caller", CALLER, props + '<ItemGroup><ProjectReference '
                   'Include="../gate/Gate.csproj"/></ItemGroup>')
    oracle = build(out / "oracle", "Reference", REFERENCE, "<OutputType>Exe</OutputType>" + props +
                   '<ItemGroup><ProjectReference Include="../caller/Caller.csproj"/></ItemGroup>')
    reference = run(out, "reference", ["dotnet", "exec", "--fx-version", "10.0.14", oracle])
    require(reference.returncode == 0, reference.stderr.decode("utf8", errors="replace"))
    lines = reference.stdout.decode("utf8").splitlines()
    source, target, mvid = lines[0].split()
    require(source.startswith("0A") and target == "0600010D", "unexpected Sum declaration")
    require(all(len(row.split()) == len(INPUTS) for row in lines[1:3]), "reference input count")
    with (EVIDENCE / "loads.csv").open(encoding="utf8") as stream:
        locked = {row["file"]: row["sha256"] for row in csv.DictReader(stream)}
    local = {p.name: p for p in (caller, gate)}
    images = [Path(line) for line in lines[3:]]
    require(images[0].name == "Caller.dll" and len({p.name for p in images}) == len(images), "root")
    hashes = {}
    for path in images:
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        if path.name in local:
            require(path.read_bytes() == local[path.name].read_bytes(), path.name)
        else:
            require(path.samefile(runtime / path.name) and locked[path.name] == digest, path.name)
        hashes[path.name] = digest
    require({"Caller.dll", "Gate.dll", "System.Linq.dll", "System.Runtime.dll",
             "System.Private.CoreLib.dll"} <= hashes.keys(), "missing required images")
    (out / "hashes.json").write_text(json.dumps(hashes, indent=2), encoding="ascii")
    print("closure", *hashes, flush=True)
    return [source, target, mvid, *lines[1].split(), *lines[2].split(), *images]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("runtime", "out", "host"):
        parser.add_argument("--" + name, type=Path, required=True)
    opts = parser.parse_args()
    output = opts.out.resolve()
    args = prepare(output, opts.runtime.resolve())
    result = run(output, "closure", [opts.host.resolve(), *args])
    print(result.stdout.decode("utf8", errors="replace"), end="")
    require(result.returncode == 0, result.stderr.decode("utf8", errors="replace"))
