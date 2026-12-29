"""Check actual List<int>.Count frames against the pinned .NET 10.0.14 implementation.

python -B tests/compat/bcl_audit/list_count.py --hosts HOSTS --runtime FX --out NEW [--trim]
Use --trim after enabling the managed mutations and TrimExcess.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from decimal_scale import capture
from external_cases import build
from list_add import COLLECTIONS
from migration import require


CS = r"""
using System;
using System.Collections.Generic;

public static class Entry {
    public static int Empty(int x) => new List<int>(x & 7).Count;
    public static int Changes(int x) {
        var list = new List<int>(1);
        list.Add(x);
        int one = list.Count;
        list.Add(~x);
        int two = list.Count;
        list.RemoveAt(0);
        int three = list.Count;
        list.Clear();
        return one * 1000 + two * 100 + three * 10 + list.Count;
    }
    public static int Alias(int x) {
        var a = new List<int>();
        var b = new List<int>();
        var c = (x & 1) == 0 ? a : b;
        c.Add(x);
        return a.Count * 10 + b.Count;
    }
    public static int Null(int x) {
        List<int> list = null;
        try { return list.Count; }
        catch (NullReferenceException) { return x; }
    }
    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        var target = typeof(List<int>).GetProperty("Count").GetMethod;
        var core = typeof(object).Module;
        var il = target.GetMethodBody().GetILAsByteArray();
        if (target.Module != core || target.MetadataToken != 0x0600A445 ||
            Convert.ToHexString(core.ResolveSignature(target.MetadataToken)) != "200008" ||
            il.Length != 7 || il[0] != 2 || il[1] != 0x7b || il[6] != 0x2a) throw new Exception();
        var field = core.ResolveField(BitConverter.ToInt32(il, 2), new[] {typeof(int)}, null);
        if (field.DeclaringType != typeof(List<int>) || field.Name != "_size" ||
            field.FieldType != typeof(int) || field.IsStatic) throw new Exception();
        Console.Error.WriteLine(core.FullyQualifiedName);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] {Empty, Changes, Alias, Null}) {
            var method = run.Method;
            var instructions = method.GetMethodBody().GetILAsByteArray();
            for (int pc = 0; pc + 5 <= instructions.Length; pc++) {
                if (instructions[pc] != 0x6f && instructions[pc] != 0x28) continue;
                int operand = BitConverter.ToInt32(instructions, pc+1);
                if (method.Module.ResolveMethod(operand) == target)
                    Console.Error.WriteLine($"{method.Name}\t{method.MetadataToken:X8}\tIL_{pc:X4}\t{operand:X8}");
                pc += 4;
            }
            Console.WriteLine($"Entry\t{method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
        }
    }
}
"""


def verify(hosts, runtime, out, trim=False):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(path) == images[path.name] for path in fx), "framework drift")
    project = "<OutputType>Exe</OutputType><OutputPath>bin/Release/</OutputPath>" + PROJECT
    caller = build(out / "caller", "ListCount", CS, project)
    ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         capture_output=True, check=True, timeout=90)
    (out / "oracle.tsv").write_bytes(ref.stdout)
    (out / "sites.tsv").write_bytes(ref.stderr)
    core, *rows = ref.stderr.decode().splitlines()
    require(digest(Path(core)) == CORE, "reference implementation")
    expected = {name: list(map(int, values)) for _, name, *values in
                (line.split("\t") for line in ref.stdout.decode().splitlines())}
    visits = {"Empty": 1, "Changes": 4, "Alias": 2, "Null": 1}
    require(tuple(expected) == tuple(visits) and expected["Null"] == list(INPUTS), "wrong oracle")
    sites = {name: [] for name in visits}
    for row in rows:
        name, method, pc, member = row.split("\t")
        sites[name].append(("Entry::" + name, digest(caller), method, pc, member,
                            CORE, "0600A445", "System.Collections.Generic.List`1::get_Count"))
    require({key: len(rows) for key, rows in sites.items()} == visits, "site drift")
    roots = [site for name in visits if name != "Null" for _ in INPUTS for site in sites[name]]
    for label, images in (("normal", fx), ("reverse", fx[::-1]), ("missing", [fx[0], fx[-1]])):
        values, trace, frames = capture(hosts, images, out, caller, label, visits, expected)
        if label == "missing":
            require(not frames and not trace and all(status == 5 for _, status in values.values()),
                    "missing CoreLib did not reject before execution")
            continue
        require(all(values[name, x] == (value, 0) for name in visits
                    for x, value in zip(INPUTS, expected[name], strict=True)), "value drift")
        if trim:
            from list_trim_linked import check_readers
            frames = check_readers(frames, digest(caller), "count")
        require([f.row for f in frames] == roots and
                all(f.outcome == "return" and not f.children for f in frames), "Count execution drift")
        require(not any(row[2:4] == ["100B8", "00000004"] for row in trace), "native Count fallback")
    print("PASS List<int>.Count 35 original returns per order, 5 null receivers, missing CoreLib rejection")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--trim", action="store_true")
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.trim)
