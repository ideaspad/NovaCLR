"""TASK-027. Keep declaring-type and method locals distinct across imported generic calls.

python -B imported_generic_frames.py --hosts HOSTS --runtime FX --out NEW [--reference CACHE]
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import INPUTS, digest, invoke
from external_cases import build
from imported_constructed_classes import PROPS, check
from migration import require
from scalar_cases import framework

LIB = """namespace Remote;
public sealed class Leaf
{
    public int Number;
    public Leaf(int x) { Number = x; }
}
public sealed class Shelf<T>
{
    public T Item { get; set; }
    public int Flag;
    public Shelf(T item) { Item = item; }
    public U Select<U>(T next, U on, U off)
    {
        T old = Item;
        U chosen = on;
        int n = Flag & 3;
        while (n-- > 0) chosen = off;
        Item = next;
        System.GC.Collect();
        Item = old;
        return chosen;
    }
    public T Swap<U>(U hint, T next)
    {
        T old = Item;
        Item = next;
        System.GC.Collect();
        if (Flag == 0) return old;
        Item = old;
        return next;
    }
    public U Choose<U>(T next, U value) where U : class
    {
        Item = next;
        return value;
    }
    public U Echo<U>(U value) => value;
    public U[] Vector<U>(U[] values, T next)
    {
        U[] selected = values;
        int n = Flag & 3;
        while (n-- > 0) selected = null;
        Item = next;
        System.GC.Collect();
        return selected;
    }
}
"""
APP = r"""using System;
using Remote;
public static class Entry
{
    public static int Control(int x) => new Shelf<int>(x).Item;
    public static int IntString(int x)
    {
        var s = new Shelf<int>(x + 3) { Flag = x };
        string result = s.Select<string>(~x, "xyz", "z");
        return result.Length * 5 - s.Item;
    }
    public static int StringInt(int x)
    {
        var s = new Shelf<string>("abcdef") { Flag = x };
        int result = s.Select<int>("c", x, ~x);
        return result - s.Item.Length;
    }
    public static int Mixed(int x)
    {
        var s = new Shelf<int>(x) { Flag = x };
        int n = s.Select<int>(x + 8, x, ~x);
        string a = s.Select<string>(5, "abcd", "ab");
        int m = s.Select<int>(0, ~x, x);
        return n - m + 3 * a.Length - s.Item;
    }
    public static int Inverse(int x)
    {
        var s = new Shelf<string>("abc") { Flag = x };
        string a = s.Select<string>("z", "ab", "abcde");
        int n = s.Select<int>("y", ~x, x);
        return s.Item.Length * 7 + n - a.Length;
    }
    public static int Named(int x)
    {
        var s = new Shelf<Leaf>(new Leaf(x)) { Flag = x };
        int n = s.Select<int>(new Leaf(~x), x + 3, x - 9);
        string a = s.Select<string>(new Leaf(99), "abc", "zx");
        return n + s.Item.Number + a.Length;
    }
    public static int TwinNamed(int x)
    {
        var s = new Twin.Shelf<Twin.Leaf>(new Twin.Leaf(~x)) { Flag = x };
        string a = s.Select<string>(new Twin.Leaf(x), "abc", "zx");
        return s.Item.Number + a.Length;
    }
    public static int Returned(int x)
    {
        var s = new Shelf<Leaf>(new Leaf(x)) { Flag = x };
        Leaf old = s.Swap<string>("x", new Leaf(~x));
        return old.Number - s.Item.Number;
    }
    public static int Array(int x)
    {
        var s = new Shelf<object[]>(new object[] { new Leaf(x) }) { Flag = x };
        int n = s.Select<int>(new object[] { new Leaf(~x) }, ~x, 5);
        return ((Leaf)s.Item[0]).Number - n;
    }
    public static int ClassOnly(int x)
    {
        var s = new Shelf<int>(x);
        string chosen = s.Choose<string>(~x, "xyz");
        return s.Item - chosen.Length;
    }
    public static int Direct(int x)
    {
        var s = new Shelf<int>(x);
        return s.Echo<int>(x + 3) - s.Echo<string>("xyz").Length;
    }
    public static int Vector(int x)
    {
        var s = new Shelf<Leaf>(new Leaf(x));
        int[] result = s.Vector<int>(new[] { x, 3 }, new Leaf(~x));
        return result[0] - s.Item.Number;
    }
    public static int Texts(int x)
    {
        var s = new Shelf<int>(x) { Flag = x };
        string[] result = s.Vector<string>(new[] { "abc" }, ~x);
        return result == null ? s.Item : result[0].Length;
    }
    public static int Immediate(int x) => new Shelf<int>(x).Echo<int>(~x);
    private static void Write(Converter<int,int> f)
    {
        Console.Error.WriteLine(f.Method.Name + "\t" +
            Convert.ToHexString(f.Method.GetMethodBody().GetILAsByteArray()));
        int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine(f.Method.Name + "\t" + string.Join("\t", System.Array.ConvertAll(xs, f)));
    }
    private static void Locals(Type closed, Type argument)
    {
        var method = closed.GetMethod("Select").MakeGenericMethod(argument);
        foreach (var slot in method.GetMethodBody().LocalVariables)
            Console.Error.WriteLine($"#{closed}\t{argument}\t{slot.LocalIndex}\t{slot.LocalType}");
    }
    public static void Main()
    {
        Locals(typeof(Shelf<int>), typeof(string));
        Locals(typeof(Shelf<string>), typeof(int));
        Locals(typeof(Shelf<Leaf>), typeof(string));
        Locals(typeof(Shelf<object[]>), typeof(int));
        foreach (var m in typeof(Shelf<>).GetMethods(
                 System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.Instance |
                 System.Reflection.BindingFlags.DeclaredOnly))
            Console.Error.WriteLine($"@{m.Name}\t{m.MetadataToken:X8}\t" +
                                    Convert.ToHexString(m.GetMethodBody().GetILAsByteArray()));
        Write(Control); Write(IntString); Write(StringInt); Write(Mixed); Write(Inverse);
        Write(Named); Write(TwinNamed); Write(Returned); Write(Array); Write(ClassOnly); Write(Direct); Write(Vector);
        Write(Texts); Write(Immediate);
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


def spec_sites(code):
    return [(i, int.from_bytes(code[i + 1:i + 5], "little"))
            for i in range(len(code) - 4) if code[i] in (0x28, 0x6f) and code[i + 4] == 43]


def variants(caller, library, methods, out):
    source = caller.read_bytes()
    for name, bad, site, donor, other in (
            ("wrong_method", "Mixed", 0, "Mixed", 1),
            ("wrong_owner", "Mixed", 0, "StringInt", 0),
            ("wrong_image", "TwinNamed", 0, "Named", 1)):
        # Exchange real MethodSpecs one axis at a time. These calls all target
        # a Select with the same source MethodDef RID in the two assemblies.
        code = methods[bad]
        offset, before = spec_sites(code)[site]
        after = spec_sites(methods[donor])[other][1]
        require(source.count(code) == 1 and before != after, name + " call site")
        changed = code[:offset + 1] + after.to_bytes(4, "little") + code[offset + 5:]
        copy = out / (name + ".dll")
        copy.write_bytes(source.replace(code, changed))
        yield name, copy, library, bad, 3, f" IL_{offset:04X}: "

    # Choose<U> has a class constraint. Change the MethodSpec from string
    # to int without changing the named method or its declaring type.
    shape = bytes.fromhex("03 0A 01 0E")
    require(source.count(shape) == 1, "unique string MethodSpec blob")
    copy = out / "constraint.dll"
    copy.write_bytes(source.replace(shape, shape[:-1] + b"\x08"))
    yield "constraint", copy, library, "ClassOnly", 5, "generic special constraint failed"

    # StandAloneSig is [!0, !!0, int32]. Change only the variable kind,
    # retaining index zero and the method body, including its class flags.
    source = library.read_bytes()
    locals_blob = bytes.fromhex("07 07 03 13 00 1E 00 08")
    require(source.count(locals_blob) == 1, "unique local signature")
    for name, position, other, bad, at in (("class_local", 3, 5, "IntString", 6),
                                            ("method_local", 5, 3, "StringInt", 8)):
        changed = bytearray(locals_blob)
        changed[position] = changed[other]
        copy = out / (name + ".dll")
        copy.write_bytes(source.replace(locals_blob, changed))
        yield name, caller, copy, bad, 3, f" IL_{at:04X}: operand type mismatch"


def audit(label, root, methods, events, managed, caller, libraries):
    slots = [r.split("\t") for r in (root / "locals.tsv").read_text(encoding="utf-8").splitlines()]
    expected = []
    for owner, argument in (("System.Int32", "System.String"), ("System.String", "System.Int32"),
                            ("Remote.Leaf", "System.String"), ("System.Object[]", "System.Int32")):
        for i, actual in enumerate((owner, argument, "System.Int32")):
            expected.append([f"Remote.Shelf`1[{owner}]", argument, str(i), actual])
    require(slots == expected, "independent declaring and method locals")
    bodies = {name: (token, bytes.fromhex(code)) for name, token, code in
              (r.split("\t") for r in (root / "members.tsv").read_text(encoding="utf-8").splitlines())}
    source = digest(caller)
    targets = {lib.stem: digest(lib) for lib in libraries}
    entries = {}
    stack = []
    for line in managed.read_text(encoding="utf-8").splitlines():
        row = line.split("\t")
        require(len(row) == 9, label + " managed shape")
        if row[-1] == "return":
            require(stack and row[:-1] == stack.pop()[:-1], label + " balanced returns")
            continue
        require(row[-1] == "enter", label + " managed action")
        if row[4].startswith("2B"):
            require(not stack and row[1] == source, label + " original caller")
            name = row[0].removeprefix("Entry::")
            library = "Twin" if name == "TwinNamed" else "Remote"
            kind = {"Returned": "Swap", "Direct": "Echo", "Immediate": "Echo", "Vector": "Vector",
                    "Texts": "Vector", "ClassOnly": "Choose"}.get(name, "Select")
            require(row[5] == targets[library] and row[6] == bodies[kind][0] and
                    row[7] == library + ".Shelf`1::" + kind, label + " imported method " + name)
            entries.setdefault(name, []).append((int(row[3][3:], 16), int(row[4], 16)))
        stack.append(row)
    require(not stack, label + " outstanding call")
    wanted = {name: spec_sites(code) * len(INPUTS) for name, code in methods.items() if name != "Control"}
    require(entries == wanted and sum(map(len, entries.values())) == 90, label + " MethodSpec sites")
    collections = [r for r in events if r[2] == "10079"]
    require(len(collections) == 70, label + " GC count")
    for row in collections:
        token, body = bodies[row[0].split("::")[-1]]
        require(token == row[5] and body[int(row[1][3:], 16)] == 0x28, label + " GC in original method")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--reference", type=Path)
    opts = parser.parse_args()
    out = opts.out.resolve()
    out.mkdir(parents=True)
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
    require(len(values) == 14 and all(len(row) == len(INPUTS) for row in values.values()), "oracle shape")
    methods = {k: bytes.fromhex(v) for k, v in (r.split("\t") for r in
               (root / "code.tsv").read_text(encoding="utf-8").splitlines())}
    require(methods.keys() == values.keys() and methods["Immediate"][8] == 0x28, "original direct call")
    mutants = list(variants(caller, libraries[0], methods, out))
    refs = framework(opts.runtime.resolve())
    for label, images in (("isolated", libraries), ("loaded", refs + libraries[::-1])):
        results, events, managed = invoke(opts.hosts.resolve(), out, label, images, caller, values)
        check(label, results, events, values, {})
        audit(label, root, methods, events, managed, caller, libraries)
        for name, app, remote, bad, status, reason in mutants:
            key = label + "_" + name
            subset = {entry: values[entry] for entry in (bad, "Control")}
            sources = [remote if p == libraries[0] else p for p in images]
            results, trace, edges = invoke(opts.hosts.resolve(), out, key, sources, app, subset)
            check(key, results, trace, subset, {bad: status})
            log = (out / (key + ".priority_plain.log")).read_text(encoding="utf-8")
            require(log.count(reason) == len(INPUTS) and
                    "Entry::" + bad + "\t" not in edges.read_text(encoding="utf-8"), key + " rejected before execution")
        print("PASS", label, len(values) * len(INPUTS), len(events), "mutants", len(mutants))
    for path in [caller, *libraries]:
        print(path.name, digest(path))


if __name__ == "__main__":
    main()
