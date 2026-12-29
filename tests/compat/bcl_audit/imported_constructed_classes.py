"""TASK-027. Constructed generic classes retaining reference graphs across application DLLs.

python -B imported_constructed_classes.py --hosts HOSTS --runtime FX --out NEW
Use --reference DIR to replay a previously generated input and independent .NET oracle.
Requires SDK 10.0.403 and .NET 10.0.14 x64. Both hosts must agree in both load orders.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


LIB = """namespace Remote;
public sealed class Leaf
{
    public int Number;
    public object Marker;
    public Leaf(int x) { Number = x; }
}
public sealed class Holder
{
    public Leaf Child;
    public int Number() => Child.Number;
}
public sealed class Packet<T>
{
    public T Value;
}
public sealed class Crate<T>
{
    public T Item;
    public int Code;
    public object Marker;
    public Crate() { }
    public Crate(T item) { Item = item; Code = 32; }
}
public sealed class Shelf<T> where T : class
{
    public readonly T Value;
    public Shelf(T item) { Value = item; }
}
public sealed class Group<T>
{
    public T[] Items;
    public Group(T[] values) { Items = values; }
}
public sealed class Initialized<T>
{
    static Initialized() { Counter = 7; }
    public static int Counter;
    public T Item;
}
public sealed class Finalized<T>
{
    ~Finalized() { }
    public T Item;
}
"""
APP = r"""using System;
using System.Runtime.CompilerServices;
using Remote;
public sealed class Witness
{
    ~Witness() { Entry.Released++; }
}
public static class Entry
{
    public static int Released;
    private static int Count()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        return Released;
    }
    public static int Simple(int x)
    {
        var item = new Packet<Leaf> { Value = new Leaf(x) };
        GC.Collect();
        return item.Value.Number;
    }
    public static int Construct(int x)
    {
        var box = new Crate<Leaf>(new Leaf(x));
        GC.Collect();
        return box.Item.Number + box.Code;
    }
    public static int ConstructTwin(int x)
    {
        var box = new Twin.Crate<Twin.Leaf>(new Twin.Leaf(x));
        GC.Collect();
        return box.Item.Number + box.Code;
    }
    public static int Different(int x)
    {
        var left = new Crate<Leaf>(new Leaf(x));
        var right = new Twin.Crate<Twin.Leaf>(new Twin.Leaf(~x));
        left.Code++;
        right.Code += 3;
        GC.Collect();
        return left.Item.Number + left.Code - right.Item.Number - right.Code;
    }
    public static int Words(int x)
    {
        var item = new Crate<string>(x > 0 ? "warm" : "rainfall");
        GC.Collect();
        return item.Item.Length + x;
    }
    public static int Integer(int x)
    {
        var item = new Crate<int>(x);
        GC.Collect();
        return item.Item + item.Code;
    }
    public static int Specialize(int x)
    {
        var numbers = new Crate<int>(x);
        var words = new Crate<string>("three");
        var leaves = new Crate<Leaf>(new Leaf(x - 4));
        GC.Collect();
        return numbers.Item + words.Item.Length + leaves.Item.Number;
    }
    public static int Rewrite(int x)
    {
        var item = new Crate<Leaf>();
        int zero = item.Item == null ? 80 : 1;
        item.Item = new Leaf(x);
        int first = item.Item.Number;
        item.Item = new Leaf(~x);
        GC.Collect();
        return zero + item.Item.Number - first;
    }
    public static int ReadOnly(int x)
    {
        var holder = new Shelf<Leaf>(new Leaf(x));
        GC.Collect();
        return holder.Value.Number;
    }
    public static int NullItem(int x)
    {
        try { return new Crate<Leaf>(null).Item.Number; }
        catch (NullReferenceException) { return x + 11; }
    }
    public static int Through(int x)
    {
        var item = new Crate<Holder>(new Holder { Child = new Leaf(x) });
        GC.Collect();
        return item.Item.Number();
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Crate<Leaf> Make()
    {
        return new Crate<Leaf>(new Leaf(9) { Marker = new Witness() }) { Marker = new Witness() };
    }
    public static int Release(int x)
    {
        Released = 0;
        var item = Make();
        int first = Count();
        item.Item = null;
        int middle = Count();
        item.Marker = null;
        return first * 100 + middle * 10 + Count();
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Crate<object> MakeObject() => new Crate<object>(new Witness());
    public static int ReleaseObject(int x)
    {
        Released = 0;
        var item = MakeObject();
        int before = Count();
        item.Item = null;
        return before * 10 + Count();
    }
    public static int CrossOwner(int x)
    {
        var item = new Crate<Twin.Leaf>(new Twin.Leaf(x));
        return item.Item.Number;
    }
    public static int NeedsInitializer(int x)
    {
        var item = new Initialized<Leaf> { Item = new Leaf(x) };
        return item.Item.Number;
    }
    public static int NeedsFinalizer(int x)
    {
        var item = new Finalized<Leaf> { Item = new Leaf(x) };
        return item.Item.Number;
    }
    public static int OpenAction(int x)
    {
        var item = new Packet<object>();
        item.Value = new Leaf(x);
        GC.Collect();
        return ((Leaf)item.Value).Number;
    }
    public static int WrapNumbers(int x)
    {
        var b = new Crate<int[]>(new int[1]);
        b.Item[0] = x;
        GC.Collect();
        return b.Code + b.Item[0];
    }
    public static int WrapStrings(int x)
    {
        var b = new Crate<string[]>(new string[1]);
        b.Item[0] = x > 0 ? "abc" : "hello";
        GC.Collect();
        return b.Item[0].Length;
    }
    public static int WrapObjects(int x)
    {
        var b = new Crate<object[]>(new object[1]);
        b.Item[0] = new Leaf(x);
        GC.Collect();
        return ((Leaf)b.Item[0]).Number;
    }
    public static int NumberGroup(int x)
    {
        var b = new Group<int>(new int[1]);
        b.Items[0] = x;
        GC.Collect();
        return b.Items[0];
    }
    public static int StringGroup(int x)
    {
        var b = new Group<string>(new string[1]);
        b.Items[0] = "hello";
        GC.Collect();
        return x + b.Items[0].Length;
    }
    public static int ObjectGroup(int x)
    {
        var b = new Group<object>(new object[1]);
        b.Items[0] = new Leaf(x);
        GC.Collect();
        return ((Leaf)b.Items[0]).Number;
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Group<object> GroupRoot()
    {
        return new Group<object>(new object[] { new Witness(), new Witness() });
    }
    public static int ReleaseGroup(int x)
    {
        Released = 0;
        var b = GroupRoot();
        int first = Count();
        b.Items[0] = null;
        int second = Count();
        b.Items = null;
        return first * 100 + second * 10 + Count();
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Crate<object[]> ArrayRoot()
    {
        return new Crate<object[]>(new object[] { new Witness(), new Witness() });
    }
    public static int ReleaseArray(int x)
    {
        Released = 0;
        var b = ArrayRoot();
        int first = Count();
        b.Item[1] = null;
        int second = Count();
        b.Item = null;
        return first * 100 + second * 10 + Count();
    }
    private static void Write(Converter<int,int> f)
    {
        Console.Error.WriteLine(f.Method.Name + "\t" +
            Convert.ToHexString(f.Method.GetMethodBody().GetILAsByteArray()));
        int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine(f.Method.Name + "\t" + string.Join("\t", System.Array.ConvertAll(xs, f)));
    }
    public static void Main()
    {
        Write(WrapNumbers);
        Write(WrapStrings);
        Write(WrapObjects);
        Write(NumberGroup);
        Write(StringGroup);
        Write(ObjectGroup);
        Write(ReleaseGroup);
        Write(ReleaseArray);
        Write(Simple);
        Write(Construct);
        Write(ConstructTwin);
        Write(Different);
        Write(Words);
        Write(Integer);
        Write(Specialize);
        Write(Rewrite);
        Write(ReadOnly);
        Write(NullItem);
        Write(Through);
        Write(Release);
        Write(ReleaseObject);
        Write(CrossOwner);
        Write(NeedsInitializer);
        Write(NeedsFinalizer);
        Write(OpenAction);
    }
}
"""
PROPS = ("<BuildInParallel>false</BuildInParallel><LangVersion>14</LangVersion>"
         "<UseSharedCompilation>false</UseSharedCompilation></PropertyGroup>")


def create(root):
    (root / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
    for folder, name in (("lib", "Remote"), ("other", "Twin")):
        target = root / folder
        target.mkdir()
        (target / (name + ".cs")).write_text(LIB.replace("Remote;", name + ";"), encoding="utf-8")
        (target / (name + ".csproj")).write_text(
            '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><TargetFramework>net10.0</TargetFramework>' +
            PROPS + '</Project>', encoding="ascii")
    caller = build(root / "app", "Consumer", APP, '<OutputType>Exe</OutputType>' + PROPS +
                   '<ItemGroup><ProjectReference Include="../lib/Remote.csproj"/>'
                   '<ProjectReference Include="../other/Twin.csproj"/></ItemGroup>')
    result = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, check=True, timeout=90)
    (root / "oracle.tsv").write_bytes(result.stdout)
    (root / "code.tsv").write_bytes(result.stderr)


def check(label, results, events, values, refusals):
    for name, answers in values.items():
        code = refusals.get(name, 0)
        expected = [(v, 0) if not code else (2147483647 if v == -2147483648 else -2147483648, code)
                    for v in answers]
        require([results[name, x] for x in INPUTS] == expected, label + " " + name)
        if code:
            require(not any(r[4] == "Entry::" + name for r in events), label + " bad dispatch " + name)


def variants(caller, methods, out):
    # Mirror-image assemblies have identical member layouts. Their code
    # must still bind through the specific TypeRef on the closed owner.
    image = caller.read_bytes()
    body = methods["Construct"]
    require(image.count(body) == 1, "unique Construct body")
    for name, at, donor, pos, fail in (
            ("argument", 1, "ConstructTwin", 1, 6),
            ("constructor", 6, "ConstructTwin", 6, 6),
            ("field", 18, "ConstructTwin", 18, 18),
            ("scalar", 29, "Integer", 19, 29)):
        other = methods[donor]
        require(body[at] == other[pos] and body[at] in (0x73, 0x7b), name + " opcode")
        old, new = body[at + 1:at + 5], other[pos + 1:pos + 5]
        require(old != new and old[3] == new[3] == 10, name + " member")
        dll = out / (name + ".dll")
        dll.write_bytes(image.replace(body, body[:at + 1] + new + body[at + 5:]))
        yield name, dll, "Construct", fail
    # Crate<object[]> and Group<object> store the same vector. Their
    # constructors, receivers and fields must still remain distinct.
    for name, target, donor, at, fail in (
            ("vector", "NumberGroup", "StringGroup", 6, 6),
            ("samevector", "WrapObjects", "ObjectGroup", 6, 12),
            ("arrayfield", "ObjectGroup", "WrapObjects", 12, 12)):
        body, other = methods[target], methods[donor]
        require(image.count(body) == 1 and body[at] == other[at] and body[at] in (0x73, 0x7b),
                name + " original IL")
        old, new = body[at + 1:at + 5], other[at + 1:at + 5]
        require(old != new and old[3] == new[3] == 10, name + " MemberRef")
        dll = out / (name + ".dll")
        dll.write_bytes(image.replace(body, body[:at + 1] + new + body[at + 5:]))
        yield name, dll, target, fail


def trace(label, events, managed, caller, libraries):
    for name in ("Release", "ReleaseObject", "ReleaseGroup", "ReleaseArray"):
        observed = [r[2] for r in events if r[4] == "Entry::" + name and
                    ((r[0] == "Entry::Count" and r[2] in ("10079", "1007A")) or
                     (r[0] == "Witness::Finalize" and r[2] == "80"))]
        expected = ["10079", "1007A", "10079", "1007A", "80"]
        if name != "ReleaseObject":
            expected += ["10079", "1007A", "80"]
        require(observed == expected * len(INPUTS), label + " reachability " + name)
    for name, assembly in (("Construct", "Remote"), ("ConstructTwin", "Twin")):
        owner = assembly + ".Crate`1::.ctor"
        ops = [(r[1], r[2]) for r in events if r[4] == "Entry::" + name and r[0] == owner]
        expected = [("IL_0001", "28"), ("IL_0001", "10001"), ("IL_0008", "7D"), ("IL_0010", "7D")]
        require(ops == expected * len(INPUTS), label + " constructor stores " + assembly)
    targets = {path.stem: digest(path) for path in libraries}
    source = digest(caller)
    rows = [s.split("\t") for s in managed.read_text(encoding="utf-8").splitlines()]
    require(len(rows) % 2 == 0 and len(rows) > 0, label + " application calls")
    lengths = []
    for enter, leave in zip(rows[::2], rows[1::2]):
        require(len(enter) == 9 and enter[:-1] == leave[:-1] and enter[-1] == "enter" and leave[-1] == "return"
                and enter[1] == source, label + " origin")
        if enter[5] == CORE:
            require(enter[6:8] == ["060009E2", "System.String::get_Length"], label + " CoreLib")
            lengths.append(enter[0])
        else:
            require(enter[5] == targets.get(enter[7].split(".")[0]), label + " target")
    names = ("Entry::WrapStrings", "Entry::StringGroup", "Entry::Words", "Entry::Specialize")
    expected = [] if label == "isolated" else [name for name in names for _ in INPUTS]
    require(lengths == expected, label + " original String.Length calls")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for item in ("hosts", "runtime", "out"):
        parser.add_argument("--" + item, type=Path, required=True)
    parser.add_argument("--reference", type=Path)
    opts = parser.parse_args()
    out = opts.out.resolve()
    out.mkdir(parents=True)
    hosts = opts.hosts.resolve()
    refs = framework(opts.runtime.resolve())
    root = opts.reference.resolve() if opts.reference else out
    if not opts.reference:
        create(root)
    require((root / "app/Consumer.cs").read_text(encoding="utf-8") == APP and
            (root / "lib/Remote.cs").read_text(encoding="utf-8") == LIB and
            (root / "other/Twin.cs").read_text(encoding="utf-8") == LIB.replace("Remote;", "Twin;"),
            "reference source")
    caller = root / "app/bin/Release/net10.0/Consumer.dll"
    libraries = [caller.with_name(name + ".dll") for name in ("Remote", "Twin")]
    values = {r[0]: list(map(int, r[1:])) for r in
              (s.split("\t") for s in (root / "oracle.tsv").read_text().splitlines())}
    methods = {k: bytes.fromhex(v) for k, v in
               (s.split("\t") for s in (root / "code.tsv").read_text().splitlines())}
    require(len(values) == len(methods) == 25 and methods.keys() == values.keys() and
            all(len(row) == len(INPUTS) for row in values.values()), "oracle shape")
    for name in ("Release", "ReleaseObject", "ReleaseGroup", "ReleaseArray"):
        require(values[name] == [12 if name != "ReleaseObject" else 1] * len(INPUTS), "reference lifetime " + name)
    mutants = list(variants(caller, methods, out))
    for label, images in (("isolated", libraries), ("loaded", refs + libraries[::-1])):
        result, events, managed = invoke(hosts, out, label, images, caller, values)
        check(label, result, events, values, {"NeedsInitializer": 5, "NeedsFinalizer": 5, "CrossOwner": 5})
        trace(label, events, managed, caller, libraries)
        for kind, dll, bad, at in mutants:
            key = label + "_" + kind
            selected = {name: values[name] for name in (bad, "ConstructTwin", "Through")}
            result, actions, linked = invoke(hosts, out, key, images, dll, selected)
            check(key, result, actions, selected, {bad: 3})
            log = (out / (key + ".priority_plain.log")).read_text(encoding="utf-8")
            require(log.count(f" IL_{at:04X}: ") == len(INPUTS) and
                    "Entry::" + bad + "\t" not in linked.read_text(), key + " failed before execution")
        key = label + "_missing"
        selected = {name: values[name] for name in ("ConstructTwin", "Construct")}
        result, actions, linked = invoke(hosts, out, key, [p for p in images if p != libraries[1]], caller, selected)
        check(key, result, actions, selected, {"ConstructTwin": 5})
        require("Entry::ConstructTwin\t" not in linked.read_text(), key + " absent image")
        print("PASS", label, len(values) * len(INPUTS), "rows", len(events), "events", len(mutants), "mutants")
    for path in [caller, *libraries]:
        print(path.name, digest(path))


if __name__ == "__main__":
    main()
