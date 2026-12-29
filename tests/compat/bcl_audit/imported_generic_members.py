"""TASK-027. Execute the source IL behind projected generic properties and instance methods.

python -B imported_generic_members.py --hosts HOSTS --runtime FX --out NEW [--reference CACHE]
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, digest, invoke
from external_cases import build
from imported_constructed_classes import PROPS, check
from migration import require
from scalar_cases import framework

LIB = """namespace Remote;
public sealed class Leaf
{
    public int Number;
    public object Marker;
    public Leaf(int x) { Number = x; }
}
public sealed class Slot<T>
{
    public T Value { get; set; }
}
public sealed class Many<T>
{
    public T[] Items { get; set; }
}
public sealed class Cell<T>
{
    private T _stored;
    public Cell(T item) { _stored = item; }
    public T Read() => _stored;
    public T Replace(T item) { _stored = item; return _stored; }
    public void Write(T item) { _stored = item; }
}
public sealed class Stored<T>
{
    public T Value { get; set; }
    public Stored(T item) { Value = item; }
    public T Change(T item) { Value = item; return Value; }
    public int Preserve;
    public T Swap(T next)
    {
        T previous = Value;
        Value = next;
        System.GC.Collect();
        if (Preserve != 0)
        {
            Value = previous;
            return next;
        }
        return previous;
    }
}
public sealed class Hidden<T>
{
    public T Original { get; private set; }
    public Hidden(T item) { Original = item; }
    public T Read() => Original;
    public void Put_Original(T item) { Original = item; }
}
public sealed class Buffered<T>
{
    public T[] Items { get; set; }
    public Buffered(T[] items) { Items = items; }
    public int Preserve;
    public T[] Swap(T[] next)
    {
        T[] previous = Items;
        Items = next;
        System.GC.Collect();
        if (Preserve != 0)
        {
            Items = previous;
            return next;
        }
        return previous;
    }
}
public sealed class Snapshot<T>
{
    public T Original { get; }
    public Snapshot(T value) { Original = value; }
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
    public static int Control(int x) => new Leaf(x).Number;
    public static int RemoteValue(int x)
    {
        var item = new Slot<Leaf> { Value = new Leaf(x) };
        GC.Collect();
        return item.Value.Number;
    }
    public static int TwinValue(int x)
    {
        var item = new Twin.Slot<Twin.Leaf> { Value = new Twin.Leaf(x) };
        GC.Collect();
        return item.Value.Number;
    }
    public static int Integers(int x)
    {
        var item = new Slot<int> { Value = x };
        item.Value = item.Value * 3 + 11;
        return item.Value;
    }
    public static int Strings(int x)
    {
        var item = new Slot<string> { Value = x == 0 ? "a" : "words" };
        GC.Collect();
        return item.Value.Length + x;
    }
    public static int Unrelated(int x)
    {
        var a = new Slot<object> { Value = new Leaf(x) };
        var b = new Twin.Slot<object> { Value = new Twin.Leaf(~x) };
        GC.Collect();
        return ((Leaf)a.Value).Number - ((Twin.Leaf)b.Value).Number;
    }
    public static int Arrays(int x)
    {
        var item = new Slot<object[]> { Value = new object[] { new Leaf(x) } };
        GC.Collect();
        return ((Leaf)item.Value[0]).Number;
    }
    public static int Vectors(int x)
    {
        var item = new Many<object> { Items = new object[] { new Leaf(x) } };
        GC.Collect();
        return ((Leaf)item.Items[0]).Number;
    }
    public static int Numbers(int x)
    {
        var item = new Many<int> { Items = new[] { x } };
        GC.Collect();
        return item.Items[0];
    }
    public static int ReadOnly(int x)
    {
        var item = new Snapshot<Leaf>(new Leaf(x));
        GC.Collect();
        return item.Original.Number;
    }
    public static int Update(int x)
    {
        var item = new Cell<Leaf>(new Leaf(x));
        var first = item.Read();
        int second = item.Replace(new Leaf(x + 17)).Number;
        item.Write(new Leaf(~x));
        GC.Collect();
        return first.Number * 5 + second - item.Read().Number;
    }
    public static int Null(int x)
    {
        var item = new Slot<Leaf>();
        try { return item.Value.Number; }
        catch (NullReferenceException) { return x + 3; }
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Slot<Leaf> Make() => new Slot<Leaf> { Value = new Leaf(1) { Marker = new Witness() } };
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Many<object> Wrap() => new Many<object> { Items = new object[] { new Witness() } };
    private static int Count()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        return Released;
    }
    public static int Release(int x)
    {
        Released = 0;
        var item = Make();
        var values = Wrap();
        int before = Count();
        item.Value = null;
        int middle = Count();
        values.Items = null;
        return before * 100 + middle * 10 + Count();
    }
    public static int Create(int x)
    {
        var cell = new Stored<Leaf>(new Leaf(x));
        GC.Collect();
        return cell.Value.Number;
    }
    public static int CreateOther(int x)
    {
        var cell = new Twin.Stored<Twin.Leaf>(new Twin.Leaf(x));
        GC.Collect();
        return cell.Value.Number;
    }
    public static int Private(int x)
    {
        var item = new Hidden<Leaf>(new Leaf(x));
        GC.Collect();
        return item.Read().Number;
    }
    public static int Forward(int x)
    {
        var item = new Stored<Leaf>(new Leaf(x));
        var first = item.Value;
        var next = item.Change(new Leaf(~x));
        GC.Collect();
        return first.Number * 7 - next.Number;
    }
    public static int Number(int x)
    {
        var item = new Stored<int>(x);
        int a = item.Value;
        int b = item.Change(x + 12);
        return a - 2 * b;
    }
    public static int Buffer(int x)
    {
        var item = new Buffered<object>(new object[] { new Leaf(x) });
        GC.Collect();
        return ((Leaf)item.Items[0]).Number;
    }
    public static int Indirect(int x)
    {
        var item = new Hidden<Leaf>(null);
        item.Put_Original(new Leaf(x));
        GC.Collect();
        return item.Original.Number;
    }
    public static int SwapNamed(int x)
    {
        var item = new Stored<Leaf>(new Leaf(x));
        var previous = item.Swap(new Leaf(~x));
        return previous.Number * 3 - item.Value.Number;
    }
    public static int SwapTwin(int x)
    {
        var item = new Twin.Stored<Twin.Leaf>(new Twin.Leaf(x));
        item.Preserve = 1;
        var previous = item.Swap(new Twin.Leaf(~x));
        return previous.Number * 3 - item.Value.Number;
    }
    public static int SwapNumber(int x)
    {
        var item = new Stored<int>(x + 9);
        int previous = item.Swap(~x);
        return previous - 2 * item.Value;
    }
    public static int SwapText(int x)
    {
        var item = new Stored<string>(x == 0 ? "x" : "long");
        item.Preserve = x;
        string previous = item.Swap("new");
        return previous.Length * 7 - item.Value.Length;
    }
    public static int SwapWrapped(int x)
    {
        var item = new Stored<object[]>(new object[] { new Leaf(x) });
        var previous = item.Swap(new object[] { new Leaf(~x) });
        return ((Leaf)previous[0]).Number - ((Leaf)item.Value[0]).Number;
    }
    public static int SwapObjects(int x)
    {
        var item = new Buffered<object>(new object[] { new Leaf(x) });
        var previous = item.Swap(new object[] { new Leaf(~x) });
        return ((Leaf)previous[0]).Number - ((Leaf)item.Items[0]).Number;
    }
    public static int SwapIntegers(int x)
    {
        var item = new Buffered<int>(new[] { x });
        item.Preserve = 1;
        int[] previous = item.Swap(new[] { ~x });
        return previous[0] * 3 - item.Items[0];
    }
    public static int SwapTexts(int x)
    {
        var item = new Buffered<string>(new[] { x == 0 ? "abc" : "a" });
        string[] previous = item.Swap(new[] { "new" });
        return previous[0].Length * 7 + item.Items[0].Length;
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Stored<Leaf> SavedLeaf()
    {
        return new Stored<Leaf>(new Leaf(71) { Marker = new Witness() });
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Buffered<object> SavedArray()
    {
        return new Buffered<object>(new object[] { new Witness() });
    }
    public static int SwapRelease(int x)
    {
        Released = 0;
        var leaf = SavedLeaf().Swap(null);
        var array = SavedArray().Swap(null);
        int before = Count();
        leaf.Marker = null;
        int middle = Count();
        array[0] = null;
        return before * 100 + middle * 10 + Count();
    }
    private static void Body(System.Reflection.MethodBase m)
    {
        string name = m.DeclaringType.GetGenericTypeDefinition().FullName + "::" + m.Name;
        string token = m.MetadataToken.ToString("X8");
        if (m.Name == "Swap")
        {
            foreach (var local in m.GetMethodBody().LocalVariables)
                Console.Error.WriteLine("#" + name + "\t" + local.LocalIndex + "\t" + local.LocalType);
        }
        Console.Error.WriteLine("@" + name + "\t" + token + "\t" +
            Convert.ToHexString(m.GetMethodBody().GetILAsByteArray()));
    }
    private static void Details(Type type)
    {
        foreach (var m in type.GetConstructors()) Body(m);
        foreach (var m in type.GetMethods(System.Reflection.BindingFlags.Public |
                                        System.Reflection.BindingFlags.NonPublic |
                                        System.Reflection.BindingFlags.Instance |
                                        System.Reflection.BindingFlags.DeclaredOnly)) Body(m);
    }
    private static void Write(Converter<int,int> f)
    {
        Console.Error.WriteLine(f.Method.Name + "\t" +
            Convert.ToHexString(f.Method.GetMethodBody().GetILAsByteArray()));
        int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine(f.Method.Name + "\t" + string.Join("\t", Array.ConvertAll(xs, f)));
    }
    public static void Main()
    {
        Details(typeof(Stored<Leaf>)); Details(typeof(Twin.Stored<Twin.Leaf>));
        Details(typeof(Hidden<Leaf>)); Details(typeof(Buffered<object>));
        Write(SwapNamed); Write(SwapTwin); Write(SwapNumber); Write(SwapText); Write(SwapWrapped);
        Write(SwapObjects); Write(SwapIntegers); Write(SwapTexts); Write(SwapRelease);
        Write(Indirect);
        Write(Create); Write(CreateOther); Write(Private); Write(Forward); Write(Number); Write(Buffer);
        Write(Control); Write(RemoteValue); Write(TwinValue); Write(Integers); Write(Strings);
        Write(Unrelated); Write(Arrays); Write(Vectors); Write(Numbers); Write(ReadOnly);
        Write(Update); Write(Null); Write(Release);
    }
}
"""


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
    il = result.stderr.splitlines(keepends=True)
    (root / "members.tsv").write_bytes(b"".join(row[1:] for row in il if row.startswith(b"@")))
    (root / "locals.tsv").write_bytes(b"".join(row[1:] for row in il if row.startswith(b"#")))
    (root / "code.tsv").write_bytes(b"".join(row for row in il if not row.startswith((b"@", b"#"))))


def variants(caller, methods, out):
    # Exchange MemberRefs in public methods. Both libraries expose matching
    # member slots. Two owners even store exactly the same object[] payload.
    image = caller.read_bytes()
    for name, target, pos, donor, other in (
            ("setter", "RemoteValue", 12, "TwinValue", 12),
            ("getter", "RemoteValue", 22, "TwinValue", 22),
            ("erased", "Unrelated", 12, "Unrelated", 30),
            ("wrapped", "Arrays", 22, "Vectors", 22),
            ("vector", "Vectors", 33, "Arrays", 33),
            ("readonly", "ReadOnly", 16, "RemoteValue", 22)):
        body, alternative = methods[target], methods[donor]
        require(image.count(body) == 1 and body[pos] == alternative[other] == 0x6f, name + " callvirt")
        old = body[pos + 1:pos + 5]
        new = alternative[other + 1:other + 5]
        require(old != new and old[3] == new[3] == 10, name + " MemberRef")
        dll = out / (name + ".dll")
        dll.write_bytes(image.replace(body, body[:pos + 1] + new + body[pos + 5:]))
        yield name, dll, target, pos
    # The caller can invoke the public wrapper. Giving the wrapper's
    # MemberRef the exact name of the hidden setter must not confer access.
    require(image.count(b"Put_Original\0") == 1 and methods["Indirect"][13] == 0x6f, "private setter")
    dll = out / "private.dll"
    dll.write_bytes(image.replace(b"Put_Original\0", b"set_Original\0"))
    yield "private", dll, "Indirect", 13


def local_signature_variants(library, bodies, out):
    # Both signatures are valid. Swap just the StandAloneSig tokens so one
    # method's !0 local becomes !0[] and the other becomes !0.
    image = library.read_bytes()
    records = {}
    for name in ("Stored", "Buffered"):
        code = bodies["Remote." + name + "`1::Swap"][1]
        require(image.count(code) == 1 and code[6] == 0x0a, name + " stloc.0")
        offset = image.index(code)
        header = image[offset - 12:offset]
        require(len(header) == 12 and int.from_bytes(header[:2], "little") >> 12 == 3 and
                header[0] & 3 == 3 and int.from_bytes(header[4:8], "little") == len(code) and
                header[-1] == 17, name + " local signature")
        records[name] = (offset, header[-4:])
    for name, source, other, entry in (("scalar_local", "Stored", "Buffered", "SwapNumber"),
                                        ("vector_local", "Buffered", "Stored", "SwapIntegers")):
        offset, original = records[source]
        replacement = records[other][1]
        require(original != replacement, "independent StandAloneSig rows")
        dll = out / (name + ".dll")
        dll.write_bytes(image[:offset - 4] + replacement + image[offset:])
        yield name, dll, entry


def nested_variants(library, bodies, out):
    image = library.read_bytes()
    # Both constructors call a setter with the same signature and the
    # same !0 index. The referenced closed generic definition must agree.
    for name, target, donor, bad in (("owner", "Stored", "Hidden", "Create"),
                                     ("private_owner", "Hidden", "Stored", "Private")):
        body = bodies["Remote." + target + "`1::.ctor"][1]
        other = bodies["Remote." + donor + "`1::.ctor"][1]
        require(image.count(body) == 1 and body[8] == other[8] == 0x28 and
                body[9:13] != other[9:13] and body[12] == other[12] == 10, name + " direct IL")
        dll = out / (name + ".dll")
        dll.write_bytes(image.replace(body, body[:9] + other[9:13] + body[13:]))
        yield name, dll, bad


def trace(label, events, managed, caller, libraries, bodies):
    for entry, collect in (("Release", []), ("SwapRelease", ["10079", "10079"])):
        timeline = [r[2] for r in events if r[4] == "Entry::" + entry and
                    ((r[0] == "Entry::Count" and r[2] in ("10079", "1007A")) or
                     (r[0].endswith("::Swap") and r[2] == "10079") or
                     (r[0] == "Witness::Finalize" and r[2] == "80"))]
        expected = collect + ["10079", "1007A", "10079", "1007A", "80", "10079", "1007A", "80"]
        require(timeline == expected * len(INPUTS), label + " collectible after clearing " + entry)
    targets = {path.stem: digest(path) for path in libraries}
    source = digest(caller)
    rows = [s.split("\t") for s in managed.read_text(encoding="utf-8").splitlines()]
    require(len(rows) % 2 == 0 and len(rows) > 0, label + " application calls")
    lengths = []
    callers = []
    entered = []
    nested = {}
    for row in rows:
        require(len(row) == 9, label + " edge shape")
        if row[-1] == "return":
            require(callers and row[:-1] == callers.pop()[:-1], label + " nested return")
            continue
        require(row[-1] == "enter", label + " event")
        if callers:
            parent = callers[-1]
            require(row[0] == parent[0] and row[1:3] == parent[5:7] and row[1] == row[5],
                    label + " nested image")
            original, code = bodies[parent[7]]
            offset = int(row[3].removeprefix("IL_"), 16)
            require(original == row[2] and code[offset] == 0x28 and
                    int.from_bytes(code[offset + 1:offset + 5], "little") == int(row[4], 16),
                    label + " original call")
            nested.setdefault(row[0], []).append(row[7].split("::")[1])
        else:
            require(row[1] == source, label + " origin")
        if row[5] == CORE:
            require(row[6:8] == ["060009E2", "System.String::get_Length"], label + " CoreLib")
            lengths.append(row[0])
        else:
            require(row[5] == targets.get(row[7].split(".")[0]), label + " target")
            if row[7] in bodies:
                require(row[6] == bodies[row[7]][0], label + " MethodDef")
        callers.append(row)
        entered.append(row)
    require(not callers, label + " unbalanced edges")
    calls = {
        "Create": ["set_Value"], "CreateOther": ["set_Value"],
        "Private": ["set_Original", "get_Original"], "Indirect": ["set_Original", "set_Original"],
        "Forward": ["set_Value", "set_Value", "get_Value"],
        "Number": ["set_Value", "set_Value", "get_Value"], "Buffer": ["set_Items"],
    }
    values = ["set_Value", "get_Value", "set_Value"]
    items = ["set_Items", "get_Items", "set_Items"]
    swaps = {
        "SwapNamed": values, "SwapTwin": values + ["set_Value"], "SwapNumber": values, "SwapText": values,
        "SwapWrapped": values, "SwapObjects": items, "SwapIntegers": items + ["set_Items"], "SwapTexts": items,
        "SwapRelease": values + items,
    }
    expected = {"Entry::" + k: v * len(INPUTS) for k, v in {**calls, **swaps}.items()}
    expected["Entry::SwapText"] = [op for x in INPUTS for op in values + (["set_Value"] if x else [])]
    require(nested == expected, label + " accessor nesting")
    for name in swaps:
        offsets = [r[1] for r in events if r[4] == "Entry::" + name and r[0].endswith("::Swap") and r[2] == "10079"]
        count = 2 if name == "SwapRelease" else 1
        require(offsets == ["IL_000E"] * (count * len(INPUTS)), label + " local lifetime " + name)
    expected = [] if label == "isolated" else [name for name, count in (
        ("Entry::SwapText", 2), ("Entry::SwapTexts", 2), ("Entry::Strings", 1)
    ) for _ in range(count * len(INPUTS))]
    require(lengths == expected, label + " original String.Length calls")
    for entry, library in (("RemoteValue", "Remote"), ("TwinValue", "Twin")):
        slot = library + ".Slot`1::"
        steps = [(r[0], r[1], r[2]) for r in events if r[4] == "Entry::" + entry and r[0].startswith(slot)
                 and r[2] in ("7D", "7B")]
        expected = [(slot + "set_Value", "IL_0002", "7D"), (slot + "get_Value", "IL_0001", "7B")]
        require(steps == expected * len(INPUTS), label + " property body " + entry)
        calls = [(r[3], r[6], r[7]) for r in entered if r[0] == "Entry::" + entry and r[7].startswith(slot)
                 and r[7] != slot + ".ctor"]
        methods = [("IL_000C", "06000003", slot + "set_Value"), ("IL_0016", "06000002", slot + "get_Value")]
        require(calls == methods * len(INPUTS), label + " property MethodDef " + entry)
    replaced = [(r[1], r[2]) for r in events if r[4] == "Entry::Update" and r[0] == "Remote.Cell`1::Replace"]
    require(replaced == [("IL_0002", "7D"), ("IL_0008", "7B")] * len(INPUTS), label + " replace body")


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
    require(len(values) == len(methods) == 29 and methods.keys() == values.keys() and
            all(len(row) == len(INPUTS) for row in values.values()), "oracle shape")
    require(values["Release"] == values["SwapRelease"] == [12] * len(INPUTS), "reference lifetime")
    signatures = [r.split("\t") for r in (root / "locals.tsv").read_text().splitlines()]
    require(signatures == [["Remote.Stored`1::Swap", "0", "Remote.Leaf"],
                           ["Twin.Stored`1::Swap", "0", "Twin.Leaf"],
                           ["Remote.Buffered`1::Swap", "0", "System.Object[]"]], "closed local types")
    bodies = {name: (token, bytes.fromhex(code)) for name, token, code in
              (s.split("\t") for s in (root / "members.tsv").read_text().splitlines())}
    mutants = list(variants(caller, methods, out))
    nested = list(nested_variants(libraries[0], bodies, out))
    locals_bad = list(local_signature_variants(libraries[0], bodies, out))
    for label, images in (("isolated", libraries), ("loaded", refs + libraries[::-1])):
        result, events, managed = invoke(hosts, out, label, images, caller, values)
        check(label, result, events, values, {})
        trace(label, events, managed, caller, libraries, bodies)
        for kind, dll, bad, at in mutants:
            key = label + "_" + kind
            selected = {name: values[name] for name in (bad, "TwinValue", "Control")}
            result, actions, linked = invoke(hosts, out, key, images, dll, selected)
            check(key, result, actions, selected, {bad: 3})
            log = (out / (key + ".priority_plain.log")).read_text(encoding="utf-8")
            require(log.count(f" IL_{at:04X}: ") == len(INPUTS) and
                    "Entry::" + bad + "\t" not in linked.read_text(), key + " failed before execution")
            if kind == "private":
                require(log.count("inaccessible imported method") == len(INPUTS), key + " private setter")
        for kind, dll, bad in nested:
            key = label + "_" + kind
            selected = {name: values[name] for name in (bad, "TwinValue", "Control")}
            altered = [dll if p == libraries[0] else p for p in images]
            result, actions, linked = invoke(hosts, out, key, altered, caller, selected)
            check(key, result, actions, selected, {bad: 3})
            log = (out / (key + ".priority_plain.log")).read_text(encoding="utf-8")
            require(log.count(" IL_0008: wrong imported closed call receiver") == len(INPUTS) and
                    "Entry::" + bad + "\t" not in linked.read_text(), key + " nested receiver")
        for kind, dll, bad in locals_bad:
            key = label + "_" + kind
            selected = {name: values[name] for name in (bad, "TwinValue", "Control")}
            altered = [dll if p == libraries[0] else p for p in images]
            result, actions, linked = invoke(hosts, out, key, altered, caller, selected)
            check(key, result, actions, selected, {bad: 3})
            log = (out / (key + ".priority_plain.log")).read_text(encoding="utf-8")
            require(log.count(" IL_0006: ") == len(INPUTS) and
                    "Entry::" + bad + "\t" not in linked.read_text(), key + " stloc.0")
        key = label + "_missing"
        selected = {name: values[name] for name in ("TwinValue", "RemoteValue")}
        result, actions, linked = invoke(hosts, out, key, [p for p in images if p != libraries[1]], caller, selected)
        check(key, result, actions, selected, {"TwinValue": 5})
        require("Entry::TwinValue\t" not in linked.read_text(), key + " absent image")
        print("PASS", label, len(values) * len(INPUTS), "rows", len(events), "events",
              len(mutants) + len(nested) + len(locals_bad), "mutants")
    for path in [caller, *libraries]:
        print(path.name, digest(path))


if __name__ == "__main__":
    main()
