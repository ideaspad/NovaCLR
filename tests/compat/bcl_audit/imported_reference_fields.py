"""TASK-027. Closed instance fields retaining reference graphs across application DLLs.

python -B imported_reference_fields.py --hosts HOSTS --runtime FX --out NEW
Use --reference DIR to replay a previously generated input and independent .NET oracle.
Requires SDK 10.0.403 and .NET 10.0.14 x64. Both hosts must agree in both load orders.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import INPUTS, digest, invoke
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
"""
APP = r"""using System;
using System.Runtime.CompilerServices;
using Remote;
public sealed class Box<T>
{
    public T Value;
    public Box(T value) { Value = value; }
    public static Box<T> Copy(Box<T> source) => (Box<T>)source.MemberwiseClone();
}
public sealed class LocalLeaf
{
    public int Number;
    public LocalLeaf(int n) { Number = n; }
}
public sealed class Shelf<T> where T : class
{
    public readonly T Item;
    public Shelf(T item) { Item = item; }
}
public sealed class Registry
{
    public Box<Leaf> Left;
    public Box<Leaf> Right;
}
public sealed class Relay<TTag>
{
    public static T Pass<T>(T item) => item;
    public static T Checked<T>(T item) where T : class => item;
    public static TTag Select<T>(TTag first, T second) => first;
    public static Box<T> Pack<T>(T value)
    {
        var item = new Box<T>(value);
        GC.Collect();
        return item;
    }
    public static T Read<T>(Box<T> box) => box.Value;
}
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
    public static int Control(int x) => new Leaf(x).Number;
    public static int Named(int x)
    {
        var h = new Holder();
        h.Child = new Leaf(x);
        GC.Collect();
        return h.Child.Number;
    }
    public static int Through(int x)
    {
        var h = new Holder();
        h.Child = new Leaf(x);
        GC.Collect();
        return h.Number();
    }
    public static int Closed(int x)
    {
        var local = new Box<Leaf>(new Leaf(x));
        GC.Collect();
        return local.Value.Number;
    }
    public static int Foreign(int x)
    {
        var item = new Packet<object>();
        item.Value = new Leaf(x);
        GC.Collect();
        return ((Leaf)item.Value).Number;
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Box<Leaf> Make() => new Box<Leaf>(new Leaf(3) { Marker = new Witness() });
    public static int Release(int x)
    {
        Released = 0;
        var b = Make();
        int before = Count();
        b.Value = null;
        return before * 10 + Count();
    }
    public static int TwinField(int x)
    {
        var b = new Twin.Holder();
        b.Child = new Twin.Leaf(~x);
        GC.Collect();
        return b.Child.Number;
    }
    public static int Identity(int x)
    {
        var left = new Box<Leaf>(new Leaf(x));
        var right = new Box<Twin.Leaf>(new Twin.Leaf(~x));
        object a = left;
        object b = right;
        GC.Collect();
        return (a is Box<Twin.Leaf> || b is Box<Leaf>) ? 123 : left.Value.Number * 3 + right.Value.Number;
    }
    public static int Rewrite(int x)
    {
        var b = new Box<Leaf>(new Leaf(x));
        var alias = b;
        GC.Collect();
        alias.Value.Number++;
        int saved = b.Value.Number;
        alias.Value = new Leaf(x + 9);
        GC.Collect();
        return saved + b.Value.Number;
    }
    public static int Local(int x)
    {
        var a = new Box<LocalLeaf>(new LocalLeaf(x));
        var b = new Box<Leaf>(new Leaf(~x));
        GC.Collect();
        return a.Value.Number - b.Value.Number;
    }
    public static int Array(int x)
    {
        var values = new Box<Leaf>[1];
        values[0] = new Box<Leaf>(new Leaf(x));
        GC.Collect();
        return values[0].Value.Number;
    }
    public static int Copy(int x)
    {
        var original = new Box<Leaf>(new Leaf(x));
        var duplicate = Box<Leaf>.Copy(original);
        original.Value.Number = x + 13;
        original.Value = null;
        GC.Collect();
        return duplicate.Value.Number;
    }
    public static int Null(int x)
    {
        var h = new Box<Leaf>(null);
        try { return h.Value.Number; }
        catch (NullReferenceException) { return x + 7; }
    }
    public static int Readonly(int x)
    {
        var holder = new Shelf<Leaf>(new Leaf(~x));
        GC.Collect();
        return holder.Item.Number;
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Holder Create()
    {
        return new Holder { Child = new Leaf(9) { Marker = new Witness() } };
    }
    public static int ReleaseForeign(int x)
    {
        Released = 0;
        var h = Create();
        int before = Count();
        h.Child = null;
        return before * 10 + Count();
    }
    public static int Chain(int x)
    {
        Released = 0;
        var b = new Box<Holder>(Create());
        int before = Count();
        b.Value.Child.Marker = null;
        return before * 10 + Count();
    }
    private static Registry Saved;
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Store()
    {
        Saved = new Registry();
        Saved.Left = Make();
        Saved.Right = Make();
    }
    public static int Static(int x)
    {
        Released = 0;
        Store();
        int before = Count();
        Saved.Left = null;
        int middle = Count();
        Saved = null;
        return before * 100 + middle * 10 + Count();
    }
    public static int Cycle(int x)
    {
        var a = new Holder();
        a.Child = new Leaf(x);
        a.Child.Marker = a;
        var root = new Box<Holder>(a);
        GC.Collect();
        return root.Value.Child.Marker == root.Value ? root.Value.Child.Number : -99;
    }
    private static T Pass<T>(T value) => value;
    public static int Generic(int x)
    {
        var b = new Box<Leaf>(new Leaf(x));
        GC.Collect();
        return Pass(b).Value.Number;
    }
    public static int GenericLeaf(int x) => Pass(new Leaf(x)).Number;
    public static int Member(int x) => Relay<int>.Pass(new Leaf(x)).Number;
    public static int MemberBox(int x) => Relay<int>.Pass(new Box<Leaf>(new Leaf(x))).Value.Number;
    public static int MemberBound(int x) => Relay<int>.Checked(new Leaf(x + 17)).Number;
    public static int Both(int x) => Relay<Leaf>.Pass(new Twin.Leaf(~x)).Number;
    public static int Select(int x) => Relay<Leaf>.Select(new Leaf(x), new Twin.Leaf(~x)).Number;
    public static int Unpack(int x)
    {
        var item = Relay<int>.Pack(new Leaf(x));
        GC.Collect();
        return Relay<int>.Read(item).Number;
    }
    public static int Alternate(int x)
    {
        var a = Relay<int>.Pack(new Leaf(x));
        var b = Relay<int>.Pack(new Twin.Leaf(~x));
        GC.Collect();
        return Relay<int>.Read(a).Number - Relay<int>.Read(b).Number;
    }
    public static int MemberArray(int x)
    {
        var pair = new Box<Leaf>[] { new Box<Leaf>(new Leaf(x)) };
        var after = Relay<int>.Pass(pair);
        pair = null;
        GC.Collect();
        return after[0].Value.Number;
    }
    public static int MemberTwin(int x) => Relay<int>.Pass(new Twin.Leaf(~x)).Number;
    public static int DirectBound(int x) => Bounded(new Leaf(x)).Number;
    private static T Bounded<T>(T value) where T : class => value;
    public static int DirectArray(int x)
    {
        var pair = new Box<Twin.Leaf>[] { new Box<Twin.Leaf>(new Twin.Leaf(~x)) };
        var after = Pass(pair);
        pair = null;
        GC.Collect();
        return after[0].Value.Number;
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
        Write(Member); Write(MemberBox); Write(MemberBound); Write(Both); Write(Select);
        Write(Unpack); Write(Alternate);
        Write(MemberArray); Write(MemberTwin); Write(DirectBound); Write(DirectArray);
        Write(Control); Write(Named); Write(Through); Write(Closed); Write(Foreign); Write(Release);
        Write(TwinField); Write(Identity); Write(Rewrite); Write(Local); Write(Array); Write(Copy);
        Write(Null); Write(Readonly); Write(ReleaseForeign); Write(Chain); Write(Static);
        Write(Cycle); Write(Generic); Write(GenericLeaf);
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


def mutations(caller, methods, out):
    image = caller.read_bytes()
    # Substitute a sibling receiver, value or closed field, keeping opcode, length,
    # field name, element type and whole-PE assembly references otherwise intact.
    for label, name, at, donor, index in (
            ("owner", "Named", 12, "TwinField", 13),
            ("value", "Named", 7, "TwinField", 8),
            ("slot", "Closed", 16, "Identity", 62)):
        body, sample = methods[name], methods[donor]
        require(image.count(body) == 1 and body[at] == sample[index] and body[at] in (0x73, 0x7b, 0x7d),
                "original IL " + label)
        old, new = body[at + 1:at + 5], sample[index + 1:index + 5]
        require(new != old and new[3] == old[3] == 10, "MemberRef " + label)
        dll = out / (label + ".dll")
        dll.write_bytes(image.replace(body, body[:at + 1] + new + body[at + 5:]))
        yield label, dll, name, 12 if label == "value" else at
    # Exchange MethodSpecs that differ only by the dependency or by
    # the closed generic and vector carrying the referenced type.
    for label, name, at, donor, index in (
            ("method", "Member", 6, "MemberTwin", 7),
            ("read", "Alternate", 29, "Alternate", 40),
            ("direct", "Generic", 16, "GenericLeaf", 6),
            ("vector", "MemberArray", 20, "DirectArray", 21)):
        body, sample = methods[name], methods[donor]
        require(image.count(body) == 1 and body[at] == sample[index] == 0x28, "original IL " + label)
        old, new = body[at + 1:at + 5], sample[index + 1:index + 5]
        require(new != old and new[3] == old[3] == 43, "MethodSpec " + label)
        dll = out / (label + ".dll")
        dll.write_bytes(image.replace(body, body[:at + 1] + new + body[at + 5:]))
        yield label, dll, name, at


def check(label, results, events, values, refusals):
    for name, answers in values.items():
        code = refusals.get(name, 0)
        expected = [(v, 0) if not code else (2147483647 if v == -2147483648 else -2147483648, code)
                    for v in answers]
        require([results[name, x] for x in INPUTS] == expected, label + " " + name)
        if code:
            require(not any(r[4] == "Entry::" + name for r in events), label + " bad dispatch " + name)


def check_trace(label, events, managed, caller, libraries):
    for name in ("Release", "ReleaseForeign", "Chain", "Static"):
        observed = [r[2] for r in events if r[4] == "Entry::" + name and
                    ((r[0] == "Entry::Count" and r[2] in ("10079", "1007A")) or
                     (r[0] == "Witness::Finalize" and r[2] == "80"))]
        expected = ["10079", "1007A", "10079", "1007A", "80"]
        if name == "Static":
            expected += ["10079", "1007A", "80"]
        require(observed == expected * len(INPUTS), label + " reachability " + name)
    targets = {path.stem: digest(path) for path in libraries}
    source = digest(caller)
    rows = [s.split("\t") for s in managed.read_text(encoding="utf-8").splitlines()]
    require(len(rows) % 2 == 0 and len(rows) > 0, label + " application calls")
    for enter, leave in zip(rows[::2], rows[1::2]):
        require(len(enter) == 9 and enter[:-1] == leave[:-1] and enter[-1] == "enter" and leave[-1] == "return"
                and enter[1] == source and enter[5] == targets.get(enter[7].split(".")[0]), label + " target")
    for name in ("Remote", "Twin"):
        require(any(row[7] == name + ".Leaf::.ctor" for row in rows), label + " constructor " + name)
    require(sum(row[7] == "Remote.Holder::Number" for row in rows) == 2 * len(INPUTS), label + " method")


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
    require(len(values) == len(methods) == 31 and methods.keys() == values.keys() and
            all(len(row) == len(INPUTS) for row in values.values()), "oracle shape")
    for name in ("Release", "ReleaseForeign", "Chain", "Static"):
        require(values[name] == [12 if name == "Static" else 1] * len(INPUTS), "reference lifetime " + name)
    variants = list(mutations(caller, methods, out))
    for label, images in (("isolated", libraries), ("loaded", refs + libraries[::-1])):
        result, events, managed = invoke(hosts, out, label, images, caller, values)
        check(label, result, events, values, {})
        check_trace(label, events, managed, caller, libraries)
        for kind, dll, bad, at in variants:
            key = label + "_" + kind
            selected = {name: values[name] for name in (bad, "TwinField", "Control")}
            result, trace, linked = invoke(hosts, out, key, images, dll, selected)
            check(key, result, trace, selected, {bad: 3})
            log = (out / (key + ".priority_plain.log")).read_text(encoding="utf-8")
            require(log.count(f" IL_{at:04X}: ") == len(INPUTS) and
                    "Entry::" + bad + "\t" not in linked.read_text(), key + " failed before execution")
        print("PASS", label, len(values) * len(INPUTS), "rows", len(events), "events", len(variants), "mutants")
    for path in [caller, *libraries]:
        print(path.name, digest(path))


if __name__ == "__main__":
    main()
