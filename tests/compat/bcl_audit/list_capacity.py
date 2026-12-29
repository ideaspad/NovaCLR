"""Check List<int> array length reads with the pinned x64 .NET 10.0.14 runtime.

python -B tests/compat/bcl_audit/list_capacity.py --hosts HOSTS --runtime FX --out NEW [--trim] [--insert] [--add-range] [--search]
Use --trim for managed mutations and TrimExcess. Add --insert for managed Insert.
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
    public static int Empty(int x) => new List<int>(x & 7).Capacity;
    public static int Changes(int x) {
        var a = new List<int>(1);
        var b = a;
        a.Add(x);
        int first = b.Capacity;
        b.Add(~x);
        int second = a.Capacity;
        a.EnsureCapacity(7);
        b.RemoveAt(0);
        int third = a.Capacity;
        a.Clear();
        int fourth = b.Capacity;
        a.TrimExcess();
        return first * 10000 + second * 1000 + third * 100 + fourth * 10 + a.Capacity;
    }
    public static int Prefix(int x) {
        var a = new List<int>(7);
        a.Add(12); a.Add(31); a.Insert(1, 20);
        a.RemoveAt(2);
        if (a.Contains(31) || a.Contains(0)) return -1;
        a.AddRange(a);
        a.Reverse();
        a.Sort();
        a.Capacity = 5;
        var b = new List<int>(a);
        var c = a.ToArray();
        return a.Capacity * 10000 + b.Capacity * 1000 + c.Length * 100 + c[0] + c[3];
    }
    public static int Null(int x) {
        List<int> list = null;
        try { return list.Capacity; }
        catch (NullReferenceException) { return x; }
    }
    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        var target = typeof(List<int>).GetProperty("Capacity").GetMethod;
        var core = typeof(object).Module;
        var il = target.GetMethodBody().GetILAsByteArray();
        if (target.Module != core || target.MetadataToken != 0x0600A443 ||
            Convert.ToHexString(core.ResolveSignature(target.MetadataToken)) != "200008" ||
            Convert.ToHexString(il) != "027B4920000A8E692A") throw new Exception();
        var field = core.ResolveField(BitConverter.ToInt32(il, 2), new[] {typeof(int)}, null);
        if (field.DeclaringType != typeof(List<int>) || field.Name != "_items" ||
            field.FieldType != typeof(int[]) || field.IsStatic) throw new Exception();
        // Oracle only. Hold references across operations to distinguish retained
        // slots from a capacity counter or a fresh, zero-filled array per read.
        int[] Items(List<int> list) => (int[])field.GetValue(list);
        var a = new List<int>();
        var empty = Items(a);
        if (empty.Length != 0 || empty != Items(new List<int>(0))) throw new Exception();
        a.Capacity = 2;
        var first = Items(a);
        a.Add(17); a.Add(23); a.RemoveAt(0); a.Clear();
        if (Items(a) != first || first.Length != 2 || first[0] != 23 || first[1] != 23)
            throw new Exception();
        a.Add(42); a.Capacity = 3;
        var next = Items(a);
        if (next == first || next.Length != 3 || first[0] != 42 || next[0] != 42 || next[1] != 0)
            throw new Exception();
        a.Clear(); a.Capacity = 0;
        if (Items(a) != empty) throw new Exception();

        Console.Error.WriteLine(core.FullyQualifiedName);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] {Empty, Changes, Prefix, Null}) {
            var m = run.Method;
            var code = m.GetMethodBody().GetILAsByteArray();
            for (int pc = 0; pc + 5 <= code.Length; pc++) {
                if (code[pc] != 0x6f && code[pc] != 0x28) continue;
                int operand = BitConverter.ToInt32(code, pc+1);
                if (m.Module.ResolveMethod(operand) == target)
                    Console.Error.WriteLine($"{m.Name}\t{m.MetadataToken:X8}\tIL_{pc:X4}\t{operand:X8}");
                pc += 4;
            }
            Console.WriteLine($"Entry\t{m.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
        }
    }
}
"""


def verify(hosts, runtime, out, trim=False, insert=False, add_range=False, search=False):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(path) == images[path.name] for path in fx), "framework drift")
    project = "<OutputType>Exe</OutputType><OutputPath>bin/Release/</OutputPath>" + PROJECT
    caller = build(out / "caller", "ListCapacity", CS, project)
    ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         capture_output=True, check=True, timeout=90)
    (out / "oracle.tsv").write_bytes(ref.stdout)
    (out / "sites.tsv").write_bytes(ref.stderr)
    core, *rows = ref.stderr.decode().splitlines()
    require(digest(Path(core)) == CORE, "reference implementation")
    expected = {name: list(map(int, values)) for _, name, *values in
                (line.split("\t") for line in ref.stdout.decode().splitlines())}
    visits = {"Empty": 1, "Changes": 5, "Prefix": 2, "Null": 1}
    require(tuple(expected) == tuple(visits) and expected["Null"] == list(INPUTS), "wrong oracle")
    sites = {name: [] for name in visits}
    for row in rows:
        name, method, pc, member = row.split("\t")
        sites[name].append(("Entry::" + name, digest(caller), method, pc, member,
                            CORE, "0600A443", "System.Collections.Generic.List`1::get_Capacity"))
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
        require(not any(row[2:4] == ["100B8", "00000005"] for row in trace), "native Capacity fallback")
        if trim or insert or add_range or search:
            from list_trim_linked import check_readers
            frames = check_readers(frames, digest(caller), "capacity", insert, add_range, search)
        require([f.row for f in frames] == roots and
                all(f.outcome == "return" and not f.children for f in frames), "Capacity execution drift")
    print("PASS List<int>.Capacity 40 original returns per order, 5 null receivers, missing CoreLib rejection")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--trim", action="store_true")
    parser.add_argument("--insert", action="store_true")
    parser.add_argument("--add-range", action="store_true")
    parser.add_argument("--search", action="store_true")
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.trim, args.insert, args.add_range, args.search)
