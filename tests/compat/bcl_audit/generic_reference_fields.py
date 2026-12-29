"""TASK-026/027. Closed instance reference slots and T[] in managed constructors and user loops."""
import argparse
from collections import Counter
from pathlib import Path
import re
import subprocess

from decimal_cases import INPUTS, CORE, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


SOURCE = """using System;

public interface IRoot { }
public sealed class Peer : IRoot
{
    public int Number;
    public Peer(int value) { Number = value; }
}
public sealed class Witness
{
    ~Witness() { Entry.Finalized++; }
}
public sealed class Payload : IRoot
{
    public int Number;
    public Payload(int x) { Number = x; }
}
public sealed class Holder<T> : IRoot
{
    public T Item;
    public Holder(T item) { Item = item; }
    public static Holder<T> Duplicate(Holder<T> value) => (Holder<T>)value.MemberwiseClone();
}
public sealed class Pair<T>
{
    public T Item;
    public T[] Items;
    public Pair(T value, int count)
    {
        Items = new T[count];
        Item = value;
        GC.Collect();
        Items[0] = Item;
        Item = Items[0];
    }
    public Pair(T[] input) { Items = input; Item = input[0]; }
    public static Pair<T> Duplicate(Pair<T> value) => (Pair<T>)value.MemberwiseClone();
}
public static class Entry
{
    private static void Write(Converter<int, int> f)
    {
        if (f.Method.Name == nameof(First) || f.Method.Name == nameof(Other) ||
            f.Method.Name == nameof(LocalWrite) || f.Method.Name == nameof(PeerWrite) ||
            f.Method.Name == nameof(LocalVector) || f.Method.Name == nameof(PeerVector))
            Console.Error.WriteLine(f.Method.Name + "\\t" + Convert.ToHexString(f.Method.GetMethodBody().GetILAsByteArray()));
        int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine(f.Method.Name + "\\t" + string.Join("\\t", Array.ConvertAll(xs, f)));
    }
    private static void Transfer<T>(T[] from, T[] to)
    {
        for (int i = 0; i < from.Length; i++)
        {
            T item = from[i];
            GC.Collect();
            to[i] = item;
        }
    }
    public static int Direct(int x)
    {
        var a = new Holder<object>(new Payload(x));
        GC.Collect();
        return ((Payload)a.Item).Number;
    }
    public static int ErasedString(int x)
    {
        var a = new Holder<object>("hello");
        GC.Collect();
        return ((string)a.Item).Length + x;
    }
    public static int ErasedIntegers(int x)
    {
        var a = new Holder<object>(new int[] { x, ~x });
        GC.Collect();
        return ((int[])a.Item)[x & 1];
    }
    public static int Objects(int x)
    {
        var a = new Pair<object>(new Payload(x), 2);
        a.Items[1] = new Payload(~x);
        var b = new Pair<object>(null, 2);
        Transfer(a.Items, b.Items);
        a.Item = null;
        a.Items = null;
        GC.Collect();
        return ((Payload)b.Items[x & 1]).Number;
    }
    public static int Strings(int x)
    {
        var a = new Pair<string>("hello", 3);
        a.Items[1] = "s";
        var b = new Pair<string>(new string[3]);
        Transfer(a.Items, b.Items);
        b.Item = b.Items[x & 1];
        GC.Collect();
        return b.Item.Length + x;
    }
    public static int Integers(int x)
    {
        var a = new Pair<int>(x, 2);
        a.Items[1] = ~x;
        var b = new Pair<int>(new int[2]);
        Transfer(a.Items, b.Items);
        return b.Items[x & 1];
    }
    public static int Named(int x)
    {
        var a = new Pair<Payload>(new Payload(x), 2);
        a.Items[1] = new Payload(~x);
        var b = new Pair<Payload>(null, 2);
        Transfer(a.Items, b.Items);
        a.Item = null;
        a.Items = null;
        GC.Collect();
        return b.Items[x & 1].Number;
    }
    public static int NamedItem(int x)
    {
        var source = new Holder<Payload>(new Payload(x));
        var target = new Holder<Payload>(source.Item);
        source.Item = null;
        GC.Collect();
        return target.Item.Number;
    }
    public static int Swap(int x)
    {
        var c = new Holder<object>(new int[] { x, ~x });
        int a = ((int[])c.Item)[1];
        c.Item = "abc";
        GC.Collect();
        int b = ((string)c.Item).Length;
        c.Item = new Payload(x);
        GC.Collect();
        int d = ((Payload)c.Item).Number;
        c.Item = null;
        GC.Collect();
        return c.Item == null ? a ^ b ^ d : -9;
    }
    public static int Copy(int x)
    {
        var a = new Pair<Payload>(new Payload(x), 1);
        var b = Pair<Payload>.Duplicate(a);
        if (a == b || a.Items != b.Items || a.Item != b.Item) return 111;
        a.Items[0].Number += 7;
        a.Item = null;
        a.Items = null;
        GC.Collect();
        return b.Item.Number + b.Items[0].Number;
    }
    public static int ErasedCopy(int x)
    {
        var a = new Holder<object>("orange");
        var b = Holder<object>.Duplicate(a);
        a.Item = new Payload(x);
        var c = Holder<object>.Duplicate(a);
        a.Item = null;
        GC.Collect();
        return ((string)b.Item).Length + ((Payload)c.Item).Number;
    }
    public static int Aliased(int x)
    {
        var a = new Pair<object>(new object[1]);
        var b = new Pair<Payload>(new Payload(x), 1);
        a.Items = b.Items;
        try { a.Items[0] = new Peer(~x); }
        catch (ArrayTypeMismatchException)
        {
            GC.Collect();
            return a.Items[0] == b.Item ? ((Payload)b.Items[0]).Number : 73;
        }
        return 1;
    }
    public static int Partial(int x)
    {
        var a = new Pair<object>(new Payload(x), 2);
        var b = new Pair<Payload>(new Payload(17), 2);
        var old = new Payload(23);
        b.Items[1] = old;
        if (x < 0) a.Items[1] = new Peer(~x);
        else if (x > 0) a.Items[1] = new Payload(~x);
        try { Transfer<object>(a.Items, b.Items); }
        catch (ArrayTypeMismatchException)
        {
            GC.Collect();
            return b.Items[1] == old ? b.Items[0].Number + b.Items[1].Number : 31;
        }
        return b.Items[1] == null ? 3 : b.Items[1].Number;
    }
    public static int Nested(int x)
    {
        var a = new Pair<Payload>[1];
        a[0] = new Pair<Payload>(new Payload(x), 2);
        a[0].Items[1] = new Payload(~x);
        GC.Collect();
        if (a.GetType() != typeof(Pair<Payload>[])) return 1;
        if (a[0].GetType() != typeof(Pair<Payload>)) return 2;
        if (a[0].Items.GetType() != typeof(Payload[])) return 3;
        if (a[0].Items.GetType().GetElementType() != typeof(Payload)) return 4;
        if (typeof(Pair<Payload>) == typeof(Pair<Peer>)) return 5;
        return a[0].Items[x & 1].Number;
    }
    public static int Siblings(int x)
    {
        var a = new Pair<Peer>(new Peer(10), 1);
        var b = new Pair<Payload>(new Payload(x), 1);
        object first = a;
        object second = b;
        if (first is Pair<Payload> || second is Pair<Peer>) return -1;
        if (!(first is Pair<Peer>) || !(second is Pair<Payload>)) return -2;
        return a.Items[0].Number + b.Item.Number;
    }
    private static object retained;
    public static int Retain(int x)
    {
        var p = new Pair<Payload>(new Payload(x), 1);
        retained = p;
        return p.Item.Number;
    }
    public static int Reattach(int x)
    {
        var other = new Pair<Peer>(new Peer(x), 2);
        GC.Collect();
        var p = (Pair<Payload>)retained;
        return p.Item.Number + p.Items[0].Number + other.Item.Number;
    }
    public static int First(int x) => new Holder<Payload>(new Payload(x)).Item.Number;
    public static int Other(int x) => new Holder<Peer>(new Peer(x)).Item.Number;
    public static int LocalWrite(int x)
    {
        var p = new Holder<Payload>(null);
        p.Item = new Payload(x);
        return p.Item.Number;
    }
    public static int PeerWrite(int x)
    {
        var p = new Holder<Peer>(null);
        p.Item = new Peer(x);
        return p.Item.Number;
    }
    public static int NullField(int x)
    {
        Pair<Payload> a = x == 0 ? null : new Pair<Payload>(new Payload(x), 1);
        try { return a.Items[0].Number; }
        catch (NullReferenceException) { return 29; }
    }
    public static int Bounds(int x)
    {
        try
        {
            var a = new Pair<Payload>(new Payload(x), (x & 3) - 1);
            return a.Items[0].Number;
        }
        catch (OverflowException) { return 13; }
        catch (IndexOutOfRangeException) { return 17; }
    }
    public static int Finalized;
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    private static Pair<object> Make()
    {
        var a = new Pair<object>(new Witness(), 1);
        a.Item = new Witness();
        return a;
    }
    public static int Release(int x)
    {
        Finalized = 0;
        var a = Make();
        GC.Collect();
        GC.WaitForPendingFinalizers();
        int before = Finalized;
        a.Item = "released";
        GC.Collect();
        GC.WaitForPendingFinalizers();
        int after = Finalized;
        a.Items[0] = null;
        GC.Collect();
        GC.WaitForPendingFinalizers();
        return before * 100 + after * 10 + Finalized;
    }
    private static Holder<T[]> Wrap<T>(T[] values)
    {
        var result = new Holder<T[]>(values);
        GC.Collect();
        return result;
    }
    public static int WrappedIntegers(int x)
    {
        var a = Wrap<int>(new int[] { x, ~x });
        var b = Holder<int[]>.Duplicate(a);
        a.Item = null;
        GC.Collect();
        return b.Item[x & 1];
    }
    public static int WrappedObjects(int x)
    {
        var a = new Holder<object[]>[1];
        a[0] = Wrap<object>(new object[] { new Payload(x), "a" });
        var b = Holder<object[]>.Duplicate(a[0]);
        if (b.Item != a[0].Item) return -9;
        a[0] = null;
        GC.Collect();
        return ((Payload)b.Item[0]).Number + ((string)b.Item[1]).Length;
    }
    public static int WrappedStrings(int x)
    {
        var a = Wrap<string>(new string[] { "ab", "word" });
        if (a.GetType() != typeof(Holder<string[]>)) return 7;
        if (a.GetType() == typeof(Holder<int[]>)) return 8;
        return a.Item[x & 1].Length + x;
    }
    public static int Mixed(int x)
    {
        var a = new Pair<Payload>(new Payload(x), 1);
        var b = new Pair<Peer>(new Peer(7), 1);
        IRoot[] covariant = a.Items;
        if (covariant is Peer[]) return 2;
        if (!(covariant is Payload[])) return 3;
        try { covariant[0] = b.Item; }
        catch (ArrayTypeMismatchException)
        {
            GC.Collect();
            return ((Payload)covariant[0]).Number;
        }
        return 4;
    }
    public static int Shared(int x)
    {
        var a = new Pair<Payload>(new Payload(x), 1);
        var b = Pair<Payload>.Duplicate(a);
        var c = new Holder<Payload>(a.Item);
        a.Items = null;
        a.Item = null;
        GC.Collect();
        b.Items[0].Number += 13;
        return c.Item.Number + b.Item.Number + b.Items[0].Number;
    }
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    private static void Move<T>(T[] from, T[] to, T empty)
    {
        T value = from[0];
        from[0] = empty;
        GC.Collect();
        to[0] = value;
    }
    public static int Carry(int x)
    {
        var a = new Pair<Payload>(new Payload(x), 1);
        var b = new Pair<Payload>(null, 1);
        a.Item = null;
        Move<Payload>(a.Items, b.Items, null);
        GC.Collect();
        return a.Items[0] == null ? b.Items[0].Number : 17;
    }
    public static int CarryBox(int x)
    {
        var a = new Pair<object>(new Payload(x), 1);
        var b = new Pair<object>(null, 1);
        a.Item = null;
        Move<object>(a.Items, b.Items, null);
        var payload = (Payload)b.Items[0];
        a.Items[0] = "sum";
        Move<object>(a.Items, b.Items, null);
        return payload.Number + ((string)b.Items[0]).Length;
    }
    public static int LocalVector(int x)
    {
        var p = new Pair<Payload>(null, 1);
        p.Items = new Payload[2];
        p.Items[0] = new Payload(x);
        return p.Items[0].Number;
    }
    public static int PeerVector(int x)
    {
        var p = new Pair<Peer>(null, 1);
        p.Items = new Peer[2];
        p.Items[0] = new Peer(x);
        return p.Items[0].Number;
    }
    public static int Truncated(int x)
    {
        var p = new Holder<object>(new Payload(x));
        try { Transfer<object>(new object[] { p.Item }, new object[0]); }
        catch (IndexOutOfRangeException) { return ((Payload)p.Item).Number; }
        return 7;
    }
    public static int WrongKind(int x)
    {
        var src = new Pair<Payload>(new Payload(x), 1);
        object val = src;
        try { return ((Pair<Peer>)val).Item.Number; }
        catch (InvalidCastException) { return src.Item.Number + 3; }
    }
    public static int NullCopy(int x)
    {
        try { return Holder<Payload>.Duplicate(null).Item.Number; }
        catch (NullReferenceException) { return x ^ 7; }
    }
    public static int UnsupportedJagged(int x)
    {
        var a = new Holder<string[][]>(new string[1][]);
        return a.Item.Length;
    }
    public static int OutsideArrayKinds(int x)
    {
        var a = new Holder<long[]>(new long[1]);
        return a.Item.Length;
    }
    public static int MarkerItem(int x)
    {
        var h = new Holder<IRoot>(new Peer(x));
        object value = h;
        if (value is Holder<Peer>) return 73;
        var copy = Holder<IRoot>.Duplicate(h);
        h.Item = new Payload(~x);
        GC.Collect();
        return ((Peer)copy.Item).Number - ((Payload)h.Item).Number;
    }
    public static int MarkerVector(int x)
    {
        var src = new Pair<IRoot>(new Payload(x), 2);
        src.Items[1] = new Peer(13);
        var dst = new Pair<Payload>(new Payload(7), 2);
        try { Transfer<IRoot>(src.Items, dst.Items); }
        catch (ArrayTypeMismatchException)
        {
            GC.Collect();
            return dst.Items[1] == null ? dst.Items[0].Number + dst.Item.Number : 17;
        }
        return 19;
    }
    public static int MarkerClosed(int x)
    {
        var a = new Pair<IRoot>(new Holder<Payload>(new Payload(x)), 1);
        a.Item = null;
        GC.Collect();
        return ((Holder<Payload>)a.Items[0]).Item.Number;
    }
"""


def source():
    names = re.findall(r"public static int (\w+)\(int x\)", SOURCE)
    calls = "".join(f"        Write({name});\n" for name in names)
    return SOURCE + "    public static void Main()\n    {\n" + calls + "    }\n}\n"


def altered_images(out, caller, bodies):
    """Substitute an existing token of the same metadata table without changing the IL length."""
    code = {k: bytes.fromhex(v) for k, v in (x.split("\t") for x in bodies.decode("ascii").splitlines())}
    image = caller.read_bytes()
    require(len(code) == 6, "mutation bodies")
    for label, bad, good, index, opcode, table in (
        ("owner", "First", "Other", -11, 0x7b, 10),
        ("value", "LocalWrite", "PeerWrite", 8, 0x73, 6),
        ("vector", "LocalVector", "PeerVector", 9, 0x8d, 2),
    ):
        before, neighbor = code[bad], code[good]
        require(len(before) == len(neighbor) and before[index] == neighbor[index] == opcode,
                "unexpected source shape in " + bad)
        at = index % len(before) + 1
        old = before[at:at + 4]
        new = neighbor[at:at + 4]
        require(old != new and old[3] == new[3] == table and image.count(before) == 1,
                "ambiguous source / wrong token in " + bad)
        path = out / (label + ".dll")
        path.write_bytes(image.replace(before, before[:at] + new + before[at + 4:]))
        yield label, path, bad, good


def dispatch(label, caller, events, managed):
    calls = Counter((r[4], r[0], r[2]) for r in events)
    for name, n in (("Objects", 2), ("Strings", 3), ("Integers", 2),
                    ("Named", 2), ("Partial", 2), ("Truncated", 1), ("MarkerVector", 2)):
        require(calls["Entry::" + name, "Entry::Transfer", "10079"] == len(INPUTS) * n,
                label + " Transfer collections in " + name)
    for name, n in (("Carry", 1), ("CarryBox", 2)):
        require(calls["Entry::" + name, "Entry::Move", "10079"] == len(INPUTS) * n,
                label + " live temporary in " + name)
    for name, owner, n in (("Copy", "Pair", 1), ("ErasedCopy", "Holder", 2), ("Shared", "Pair", 1),
                           ("WrappedIntegers", "Holder", 1), ("WrappedObjects", "Holder", 1),
                           ("MarkerItem", "Holder", 1)):
        require(calls["Entry::" + name, owner + "`1::Duplicate", "1004E"] == n * len(INPUTS),
                label + " MemberwiseClone in " + name)
    require(not calls["Entry::NullCopy", "Holder`1::Duplicate", "1004E"], label + " clone of null")
    # No finalizer while both edges are present. Overwriting the field and
    # clearing the array element must each make exactly one witness unreachable.
    release = [r[2] for r in events if r[4] == "Entry::Release" and
               (r[2] == "1007A" or (r[0] == "Witness::Finalize" and r[2] == "80"))]
    require(release == ["1007A", "1007A", "80", "1007A", "80"] * len(INPUTS), label + " edge lifetime")
    rows = [line.split("\t") for line in managed.read_text().splitlines()]
    if label == "isolated":
        require(not rows, "isolated linked events")
        return
    source = digest(caller)
    require(all(len(row) == 9 and row[1] == source and
                row[5:8] == [CORE, "060009E2", "System.String::get_Length"] for row in rows),
            label + " linked target")
    names = ("ErasedString", "Strings", "Swap", "ErasedCopy", "WrappedObjects", "WrappedStrings", "CarryBox")
    expected = [("Entry::" + name, e) for name in names for _ in INPUTS for e in ("enter", "return")]
    require([(row[0], row[-1]) for row in rows] == expected, label + " original String.Length calls")


def refused(answers, status):
    return [(2147483647 if v == -2147483648 else -2147483648, status) for v in answers]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    opts = parser.parse_args()
    out = opts.out.resolve()
    out.mkdir(parents=True)
    images = framework(opts.runtime.resolve())
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
    caller = build(out / "caller", "GenericReferenceFields", source(),
                   "<OutputType>Exe</OutputType><LangVersion>14</LangVersion>"
                   "<UseSharedCompilation>false</UseSharedCompilation></PropertyGroup>")
    reference = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                               capture_output=True, check=True, cwd=out, timeout=90)
    oracle = reference.stdout
    (out / "bodies.tsv").write_bytes(reference.stderr)
    (out / "oracle.tsv").write_bytes(oracle)
    values = {r[0]: list(map(int, r[1:])) for r in (line.split("\t") for line in oracle.decode().splitlines())}
    require(len(values) == 41 and all(len(row) == len(INPUTS) for row in values.values()), "oracle shape")
    require(values["Release"] == [12] * len(INPUTS), "witness release order in the reference")
    negative = list(altered_images(out, caller, reference.stderr))
    rejected = {"UnsupportedJagged", "OutsideArrayKinds"}
    for label, deps in (("isolated", []), ("loaded", images)):
        actual, events, managed = invoke(opts.hosts.resolve(), out, label, deps, caller, values)
        for name, answers in values.items():
            expected = [(v, 0) for v in answers]
            if name in rejected:
                expected = refused(answers, 5)
                require(not any(r[4] == "Entry::" + name for r in events), label + " dispatched " + name)
            require([actual[name, x] for x in INPUTS] == expected, label + " " + name)
        dispatch(label, caller, events, managed)
        for kind, dll, bad, good in negative:
            targets = {name: values[name] for name in (bad, good, "Direct")}
            result, trace, linked = invoke(opts.hosts.resolve(), out, label + "_" + kind, deps, dll, targets)
            require(not linked.stat().st_size and not any(r[4] == "Entry::" + bad for r in trace),
                    label + " dispatched malformed " + bad)
            for name, answers in targets.items():
                expected = refused(answers, 3) if bad == name else [(v, 0) for v in answers]
                require([result[name, x] for x in INPUTS] == expected, label + " " + kind + " " + name)
        print(label, "PASS 195 closed reference rows, 10 unsupported, 15 invalid and 30 adjacent rows")


if __name__ == "__main__":
    main()
