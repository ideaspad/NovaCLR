"""TASK-031 · local closed class vectors, instance constructors and covariant stores.

python -B tests/compat/bcl_audit/closed_reference_arrays.py --runtime FX --hosts HOSTS --out NEW
Both NovaCLR hosts run the same DLL with and without the pinned .NET implementation images.
"""
import argparse
from collections import Counter
from pathlib import Path
import re
import subprocess

from decimal_cases import CORE, INPUTS, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


SOURCE = """using System;

public interface IRoot { }
public interface ICell : IRoot { }
public interface IDifferent { }
public sealed class Other : ICell { }
public sealed class Empty<T> : ICell { }
public sealed class Restricted<T> : ICell where T : class { }
public sealed class Cell<T> : ICell
{
    public readonly T Item;
    public int Number;
    public Cell(T item, int x)
    {
        Item = item;
        Number = unchecked(x * 3 + 17);
    }
}
public sealed class Guard<T>
{
    public readonly int Number;
    public Guard(int number)
    {
        if (number < 0) throw new ArgumentException();
        Number = number + 7;
    }
}
public sealed class Stamp<T>
{
    private static int next;
    public readonly int Number;
    public readonly object Item;
    static Stamp() { GC.Collect(); next = 101; }
    public Stamp(object item) { Item = item; Number = ++next; }
}
public static class Factory<T>
{
    public static Cell<T>[] Pair<U>(T first, U second, int x)
    {
        var other = new Cell<U>[1];
        other[0] = new Cell<U>(second, x);
        var items = new Cell<T>[1];
        items[0] = new Cell<T>(first, other[0].Number);
        GC.Collect();
        return items;
    }
}
public sealed class Nested<T> { }
public sealed class Finalizable<T> { ~Finalizable() {} }

public static class Entry
{
    private static void Write(Converter<int, int> f)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        if (f.Method.Name == nameof(Left) || f.Method.Name == nameof(Right) ||
            f.Method.Name == nameof(ReadonlyTarget))
            Console.Error.WriteLine(f.Method.Name + "\\t" + Convert.ToHexString(f.Method.GetMethodBody().GetILAsByteArray()));
        if (f.Method.Name == nameof(ClassArgument))
            Console.Error.WriteLine("Bound\\t" + typeof(Restricted<string>).MetadataToken);
        Console.WriteLine(f.Method.Name + "\\t" + string.Join("\\t", Array.ConvertAll(inputs, f)));
    }

    private static Cell<int> Make(int x) => new Cell<int>(x ^ 53, x);
    private static Cell<int> Read(Cell<int>[] values, int index)
    {
        GC.Collect();
        return values[index];
    }

    public static int Construct(int x)
    {
        var a = new Empty<int>[2];
        a[1] = new Empty<int>();
        GC.Collect();
        return a[0] == null && a[1].GetType() == typeof(Empty<int>) ? 11 : 13;
    }
    public static int Scalar(int x)
    {
        var a = new Cell<int>[4];
        a[x & 3] = Make(x);
        var value = Read(a, x & 3);
        value.Number += 43;
        return a[x & 3].Number ^ value.Item;
    }
    public static int TwoOwners(int x)
    {
        var a = new Cell<int>[1];
        var b = new Cell<string>[1];
        a[0] = new Cell<int>(x, x);
        b[0] = new Cell<string>("abc", ~x);
        GC.Collect();
        return b[0].Item.Length + b[0].Number - a[0].Number + a[0].Item;
    }
    public static int Wide(int x)
    {
        var a = new Cell<long>[1];
        a[0] = new Cell<long>((long)x * 8589934592L, x);
        return (int)(a[0].Item >> 33);
    }
    public static int Guarded(int x)
    {
        var a = new Guard<int>[1];
        a[0] = new Guard<int>(29);
        try { a[0] = new Guard<int>(x); }
        catch (ArgumentException) { GC.Collect(); }
        return a[0].Number;
    }
    private static int View(object[] items, int x)
    {
        items[0] = new Cell<int>(x, x);
        object prior = items[0];
        try
        {
            if (x < 0) items[0] = new Cell<uint>((uint)x, x);
            else if (x == 0) items[0] = new Empty<int>();
            else items[0] = new Cell<int>(~x, ~x);
        }
        catch (ArrayTypeMismatchException)
        {
            GC.Collect();
            return prior == items[0] ? ((Cell<int>)items[0]).Number : 79;
        }
        return prior == items[0] ? -5 : ((Cell<int>)items[0]).Number;
    }
    public static int ObjectView(int x) => View(new Cell<int>[1], x);
    private static int Replace(IRoot[] items, int x)
    {
        items[0] = new Empty<int>();
        IRoot prior = items[0];
        try
        {
            if (x < 0) items[0] = new Other();
            else if (x == 0) items[0] = new Empty<uint>();
            else items[0] = null;
        }
        catch (ArrayTypeMismatchException)
        {
            GC.Collect();
            return prior == items[0] ? 29 : 31;
        }
        return items[0] == null ? 37 : 41;
    }
    public static int InterfaceView(int x) => Replace(new Empty<int>[1], x);
    public static int InterfaceStorage(int x) => Replace(new ICell[1], x);
    private static int BadInterface(object[] items, int x)
    {
        items[0] = new Empty<int>();
        try { items[x] = new object(); }
        catch (IndexOutOfRangeException) { return 2; }
        catch (ArrayTypeMismatchException) { return items[0] is Empty<int> ? 5 : 7; }
        return 9;
    }
    public static int Priority(int x) => BadInterface(new IRoot[1], x);
    private static int Test(object value)
    {
        int n = 0;
        if (value is Empty<int>) n += 1;
        if (value is Empty<uint>) n += 2;
        if (value is IRoot) n += 4;
        if (value is ICell) n += 8;
        if (value is IDifferent) n += 16;
        try { return (Empty<int>)value == null ? n + 32 : n + 64; }
        catch (InvalidCastException) { return n + 128; }
    }
    public static int Instance(int x)
    {
        if (x < 0) return Test(new Empty<uint>());
        if (x == 0) return Test(null);
        return Test(new Empty<int>());
    }
    private static int TestArray(object[] a)
    {
        int n = 0;
        if (a is Empty<int>[]) n += 1;
        if (a is IRoot[]) n += 2;
        if (a is IDifferent[]) n += 4;
        try { return ((Empty<int>[])a).Length + n; }
        catch (InvalidCastException) { return n + 13; }
    }
    public static int Downcast(int x)
    {
        if (x < 0) return TestArray(new Empty<uint>[3]);
        if (x == 0) return TestArray(new object[7]);
        return TestArray(new Empty<int>[x & 7]);
    }
    public static int Interfaces(int x)
    {
        Type type = new Empty<int>().GetType();
        if (!typeof(ICell).IsAssignableFrom(type)) return 1;
        if (!type.IsAssignableTo(typeof(IRoot))) return 2;
        if (type.IsSubclassOf(typeof(IRoot))) return 3;
        if (typeof(IDifferent).IsAssignableFrom(type)) return 4;
        if (typeof(ICell).IsAssignableFrom(typeof(Empty<int>[]))) return 5;
        return 6;
    }
    public static int InterfaceTypes(int x)
    {
        var values = new ICell[x & 3];
        Type type = values.GetType();
        if (type != typeof(ICell[]) || type.GetArrayRank() != 1) return 1;
        if (type.GetElementType() != typeof(ICell)) return 2;
        if (type != typeof(ICell).MakeArrayType()) return 3;
        if (!type.IsAssignableFrom(typeof(Empty<int>[]))) return 4;
        if (type.IsAssignableFrom(typeof(Empty<int>[,]))) return 5;
        if (!type.IsAssignableTo(typeof(IRoot[]))) return 6;
        if (type.IsAssignableTo(typeof(IDifferent[]))) return 7;
        if (!type.IsAssignableTo(typeof(object[]))) return 8;
        if (type.IsAssignableTo(typeof(Empty<int>[]))) return 9;
        return values.Length + 10;
    }
    public static int Constrained(int x)
    {
        var items = new Restricted<string>[1];
        items[0] = new Restricted<string>();
        return items[0] is IRoot ? 7 : 11;
    }
    private static object retained;
    public static int Remember(int x)
    {
        var a = new Cell<object>[1];
        a[0] = new Cell<object>(new Cell<int>(x, ~x), x);
        retained = a[0];
        return a[0].Number;
    }
    public static int Restore(int x)
    {
        // Discover another instantiation first. The retained fields must not
        // be identified by a plan-local closed_owners ordinal.
        var a = new Cell<string>("retained", x);
        GC.Collect();
        var box = (Cell<object>)retained;
        return ((Cell<int>)box.Item).Item + box.Number + a.Item.Length;
    }
    public static int Left(int x) => new Cell<int>(x, 3).Number;
    public static int Right(int x) => new Cell<uint>((uint)x, 4).Number;
    public static int ReadonlyTarget(int x)
    {
        var item = new Cell<int>(3, 9);
        item.Number = x;
        return item.Item - item.Number;
    }
    public static int ClassArgument(int x) => new Restricted<string>() is IRoot ? x : ~x;
    public static int LiveArray(int x)
    {
        var a = new Cell<int>[2];
        a[0] = new Cell<int>(x, 5);
        a[1] = new Cell<int>(~x, 13);
        a[0] = a[1];
        a[1] = null;
        GC.Collect();
        return a[0].Item;
    }
    public static int Initializer(int x)
    {
        var a = new Stamp<int>[2];
        a[0] = new Stamp<int>(new Empty<bool>());
        var b = new Stamp<uint>(new Empty<short>());
        a[1] = new Stamp<int>(null);
        if (!(a[0].Item is Empty<bool>) || !(b.Item is Empty<short>)) return 0;
        return a[0].Number + b.Number * 3 + a[1].Number * 7;
    }
    private static Cell<T>[] Pack<T>(T value, int x)
    {
        var items = new Cell<T>[1];
        items[0] = new Cell<T>(value, x);
        GC.Collect();
        return items;
    }
    public static int MethodFactory(int x)
    {
        var left = Pack<int>(x ^ 9, ~x);
        var right = Pack<string>("second", x);
        return left[0].Item + right[0].Number - left[0].Number;
    }
    public static int OwnerFactory(int x)
    {
        var first = Factory<int>.Pair<string>(x, "s", 7);
        var second = Factory<string>.Pair<int>("t", x, x);
        return first[0].Item + first[0].Number + second[0].Number;
    }
    public static int NestedArgument(int x)
    {
        object[] items = new object[1];
        items[0] = new Nested<Empty<int>>();
        return items[0] == null ? 0 : 1;
    }
    public static int UnsupportedFinalizer(int x)
    {
        var items = new Finalizable<int>[1];
        items[0] = new Finalizable<int>();
        return items[0] == null ? 0 : 1;
    }
"""

TAGS = ("bool", "char", "sbyte", "byte", "short", "ushort", "int", "uint", "long", "ulong",
        "float", "double", "string", "object")


def source():
    body = SOURCE
    for tag in TAGS:
        body += f"""    public static int Exact{tag}(int x)
    {{
        var items = new Empty<{tag}>[1];
        items[0] = new Empty<{tag}>();
        return items[0].GetType() == typeof(Empty<{tag}>) ? x : ~x;
    }}
"""
        value = {"bool": "x < 0", "string": '"text"', "object": "new Other()"}.get(tag, f"({tag})x")
        body += f"""    public static int Payload{tag}(int x)
    {{
        {tag} value = {value};
        var cells = new Cell<{tag}>[1];
        cells[0] = new Cell<{tag}>(value, x);
        GC.Collect();
        return cells[0].Item == value ? cells[0].Number : ~cells[0].Number;
    }}
"""
    names = re.findall(r"public static int (\w+)\(int x\)", body)
    calls = "".join(f"        Write({name});\n" for name in names)
    return body + "    public static void Main()\n    {\n" + calls + "    }\n}\n"


def invalid_images(out, caller, evidence):
    """Change one source operand at a time, retaining the original method's stack shape."""
    data = caller.read_bytes()
    tokens = dict(line.split("\t") for line in evidence.decode("ascii").splitlines())
    left, right, store = (bytes.fromhex(tokens[k]) for k in ("Left", "Right", "ReadonlyTarget"))
    require(left[-6] == right[-6] == 0x7b and left[-5:-1] != right[-5:-1], "distinct field owners")
    require(store.count(b"\x7d") == 1 and store.count(b"\x7b") == 2, "readonly source shape")
    at, read = store.index(b"\x7d") + 1, store.index(b"\x7b") + 1
    require(store[at:at + 4] == left[-5:-1] != store[read:read + 4], "distinct readonly field")
    rid = int(tokens["Bound"]) & 0xffffff
    require(0 < rid < 32, "small constrained class token")
    bound = bytes((5, 0x15, 0x12, rid << 2, 1, 0x0e))
    for label, original, replacement, bad, code in (
        ("owner", left, left[:-5] + right[-5:-1] + left[-1:], "Left", 3),
        ("readonly", store, store[:at] + store[read:read + 4] + store[at + 4:], "ReadonlyTarget", 3),
        ("constraint", bound, bound[:-1] + b"\x08", "ClassArgument", 5),
    ):
        require(data.count(original) == 1 and len(original) == len(replacement), "non-unique " + label)
        dll = out / (label + ".dll")
        dll.write_bytes(data.replace(original, replacement))
        yield label, dll, bad, code


def check_dispatch(label, caller, events, managed):
    calls = Counter((r[4], r[0], r[2]) for r in events)
    for tag in TAGS:
        simple = "Entry::Exact" + tag
        full = "Entry::Payload" + tag
        require(calls[simple, "Empty`1::.ctor", "28"] == len(INPUTS), label + " constructor " + tag)
        require(calls[full, "Cell`1::.ctor", "28"] == len(INPUTS) and
                calls[full, "Cell`1::.ctor", "7D"] == 2 * len(INPUTS), label + " field stores " + tag)
    require(calls["Entry::NestedArgument", "Entry::NestedArgument", "73"] == len(INPUTS) and
            calls["Entry::NestedArgument", "Nested`1::.ctor", "28"] == len(INPUTS),
            label + " nested reference construction")
    require(calls["Entry::Guarded", "Guard`1::.ctor", "7D"] == len(INPUTS) + sum(x >= 0 for x in INPUTS),
            label + " throwing constructors must not store the final field")
    require(calls["Entry::Initializer", "Stamp`1::.cctor", "28"] == 2, label + " distinct closed initializers")
    for name, stores in (("MethodFactory", 4), ("OwnerFactory", 8)):
        require(calls["Entry::" + name, "Cell`1::.ctor", "7D"] == stores * len(INPUTS),
                label + " substituted field stores in " + name)
    rows = [line.split("\t") for line in managed.read_text().splitlines()]
    if label == "isolated":
        require(not rows, "unexpected isolated managed calls")
        return
    source_hash = digest(caller)
    require(all(len(row) == 9 and row[1] == source_hash and
                row[5:8] == [CORE, "060009E2", "System.String::get_Length"] for row in rows),
            label + " linked target identity")
    expected = [(name, event) for name in ("Entry::TwoOwners", "Entry::Restore")
                for _ in INPUTS for event in ("enter", "return")]
    require([(row[0], row[-1]) for row in rows] == expected, label + " original String.Length bodies")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    opts = parser.parse_args()
    out = opts.out.resolve()
    out.mkdir(parents=True)
    images = framework(opts.runtime.resolve())
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
    caller = build(out / "caller", "ClosedReferenceArrays", source(),
                   "<OutputType>Exe</OutputType><LangVersion>14</LangVersion>"
                   "<UseSharedCompilation>false</UseSharedCompilation></PropertyGroup>")
    reference = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                               capture_output=True, check=True, cwd=out, timeout=90)
    oracle = reference.stdout
    (out / "bodies.tsv").write_bytes(reference.stderr)
    (out / "oracle.tsv").write_bytes(oracle)
    values = {r[0]: list(map(int, r[1:])) for r in (line.split("\t") for line in oracle.decode().splitlines())}
    require(len(values) == 54 and all(len(row) == len(INPUTS) for row in values.values()), "oracle shape")
    invalid = list(invalid_images(out, caller, reference.stderr))
    rejected = {"UnsupportedFinalizer"}
    for label, deps in (("isolated", []), ("loaded", images)):
        actual, events, managed = invoke(opts.hosts.resolve(), out, label, deps, caller, values)
        for name, answers in values.items():
            expected = [(value, 0) for value in answers]
            if name in rejected:
                expected = [(-2147483648, 5)] * len(INPUTS)
                require(not any(r[4] == "Entry::" + name for r in events), label + " executed " + name)
            require([actual[name, x] for x in INPUTS] == expected, label + " " + name)
        check_dispatch(label, caller, events, managed)
        for error, dll, bad, code in invalid:
            targets = {key: values[key] for key in (bad, "Right", "Construct")}
            result, trace, linked = invoke(opts.hosts.resolve(), out, label + "_" + error, deps, dll, targets)
            require(not linked.stat().st_size, label + " unexpected linked calls in " + error)
            require(not any(row[4] == "Entry::" + bad for row in trace), label + " executed invalid " + bad)
            for name, answers in targets.items():
                expected = [(value, 0) for value in answers]
                if name == bad:
                    expected = [(2147483647 if v == -2147483648 else -2147483648, code) for v in answers]
                require([result[name, x] for x in INPUTS] == expected, label + " " + error + " " + name)
        print(label, "PASS", (len(values) - len(rejected)) * len(INPUTS), "closed reference array rows,",
              len(rejected) * len(INPUTS), "rejected unsupported rows, 15 invalid and 30 adjacent rows")


if __name__ == "__main__":
    main()
