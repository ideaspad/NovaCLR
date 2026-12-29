"""TASK-026/027. Trace closed reference fields, arrays, cycles and shallow copies.

python -B generic_field_graphs.py --runtime FX --hosts HOSTS --out NEW
Requires SDK 10.0.403, .NET 10.0.14 x64 and matching plain/audit hosts.
Exit 0 requires exact results and rejection sentinels in both loading modes.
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


SOURCE = r"""using System;
using System.Runtime.CompilerServices;

public interface IItem { }
public sealed class Payload : IItem
{
    public int Code;
    public Payload(int x) { Code = x; }
}
public sealed class Other : IItem
{
    public int Code;
    public Other(int x) { Code = x; }
}
public sealed class Witness
{
    ~Witness() { Entry.Finalized++; }
}
public sealed class Box<T> : IItem
{
    public T Value;
    public Box(T value) { Value = value; }
}
public sealed class Link<T>
{
    public T Value;
    public Link<T> Next;
    public Link(T value) { Value = value; }
}
public sealed class Tree<T>
{
    public Box<T> First;
    public Box<T>[] Items;
    public Tree(Box<T> item, int count)
    {
        Items = new Box<T>[count];
        GC.Collect();
        First = item;
        Items[0] = item;
    }
    public static Tree<T> Duplicate(Tree<T> root) => (Tree<T>)root.MemberwiseClone();
}
public sealed class Tags<T>
{
    public Box<string> Name;
    public Box<int>[] Keys;
    public Box<T[]> Group;
}
public sealed class Channel<T>
{
    public T Value;
    public T[] Items;
    public Channel(T value)
    {
        Items = new T[1];
        Value = value;
        Items[0] = value;
    }
    public static T Read(Channel<T> channel) => channel.Items[0];
}
public sealed class Envelope<T>
{
    public Box<T> Item;
    public Box<T>[] Items;
}
public sealed class Pair<T,U>
{
    public T First;
    public U Second;
}
public sealed class Unsupported<T>
{
    public Pair<T, int> Field;
}
public sealed class Registry
{
    public Box<Payload> Head;
    public Box<Other> Peer;
    public Box<Payload>[] Items;
    public Box<Other>[] Others;
    public Box<Box<int>> Nested;
    public Link<object> Chain;
    public Box<object>[] Pending;
    public static Registry Copy(Registry value) => (Registry)value.MemberwiseClone();
}
public sealed class Snapshot
{
    public Box<Other> Mutable;
    public readonly Box<Other> Item;
    public readonly Box<Other>[] Items;
    public Snapshot(int x)
    {
        Item = new Box<Other>(new Other(x));
        Items = new Box<Other>[1];
        GC.Collect();
        Items[0] = Item;
    }
}
public static class Entry
{
    private static void Write(Converter<int, int> f)
    {
        Console.Error.WriteLine(f.Method.Name + "\t" +
            Convert.ToHexString(f.Method.GetMethodBody().GetILAsByteArray()));
        if (f.Method.Name == nameof(MoveLocal))
        {
            Action<Box<Payload>[], Box<Payload>[], Box<Payload>> move = Move<Box<Payload>>;
            Console.Error.WriteLine(nameof(Move) + "\t" +
                Convert.ToHexString(move.Method.GetMethodBody().GetILAsByteArray()));
        }
        int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine(f.Method.Name + "\t" + string.Join("\t", Array.ConvertAll(xs, f)));
    }
    public static int Direct(int x)
    {
        var b = new Box<Payload>(new Payload(x));
        GC.Collect();
        return b.Value.Code;
    }
    public static int Self(int x)
    {
        var a = new Link<int>(x);
        a.Next = a;
        GC.Collect();
        return a.Next.Next.Value;
    }
    public static int Ring(int x)
    {
        var root = new Link<Payload>(new Payload(x));
        root.Next = new Link<Payload>(new Payload(~x));
        root.Next.Next = root;
        GC.Collect();
        return root.Next.Value.Code - root.Next.Next.Value.Code;
    }
    public static int Reverse(int x)
    {
        Link<int> a = null;
        for (int i = 0; i < 9; ++i) a = new Link<int>(x + i) { Next = a };
        Link<int> b = null;
        while (a != null)
        {
            var next = a.Next;
            a.Next = b;
            b = a;
            a = next;
            GC.Collect();
        }
        return b.Value + b.Next.Next.Value;
    }
    public static int Tail(int x)
    {
        var a = new Link<string>("root");
        try { return a.Next.Value.Length; }
        catch (NullReferenceException) { return x + a.Value.Length; }
    }
    public static int Inline(int x)
    {
        var t = new Tree<int>(new Box<int>(x), 2);
        t.Items[1] = new Box<int>(~x);
        t.First = null;
        GC.Collect();
        return t.Items[0].Value - t.Items[1].Value;
    }
    public static int Text(int x)
    {
        var t = new Tree<string>(new Box<string>("alpha"), 1);
        t.Items[0] = null;
        GC.Collect();
        return t.First.Value.Length + x;
    }
    public static int Both(int x)
    {
        var a = new Tree<Payload>(new Box<Payload>(new Payload(x)), 1);
        var b = new Tree<Other>(new Box<Other>(new Other(~x)), 1);
        a.Items[0] = null;
        b.First = null;
        GC.Collect();
        return b.Items[0].Value.Code - a.First.Value.Code;
    }
    public static int ThroughInterface(int x)
    {
        var a = new Tree<IItem>(new Box<IItem>(new Payload(x)), 2);
        a.Items[1] = new Box<IItem>(new Other(7));
        GC.Collect();
        return ((Payload)a.First.Value).Code + ((Other)a.Items[1].Value).Code;
    }
    public static int Alias(int x)
    {
        var a = new Tree<object>(new Box<object>(new Payload(x)), 2);
        var copy = Tree<object>.Duplicate(a);
        a.First = null;
        a.Items[0] = null;
        a.Items[1] = new Box<object>("copy");
        GC.Collect();
        return ((Payload)copy.First.Value).Code + ((string)copy.Items[1].Value).Length;
    }
    public static int Covariant(int x)
    {
        var a = new Tree<Payload>(new Box<Payload>(new Payload(x)), 1);
        object[] items = a.Items;
        try { items[0] = new Box<Other>(new Other(2)); }
        catch (ArrayTypeMismatchException)
        {
            GC.Collect();
            return a.Items[0].Value.Code;
        }
        return 11;
    }
    public static int CovariantFace(int x)
    {
        var a = new Tree<int>(new Box<int>(x), 1);
        IItem[] data = a.Items;
        try { data[0] = new Payload(~x); }
        catch (ArrayTypeMismatchException) { return a.Items[0].Value; }
        return 13;
    }
    public static int Vector(int x)
    {
        var e = new Envelope<Payload>();
        e.Items = new Box<Payload>[2];
        e.Items[0] = new Box<Payload>(new Payload(x));
        return e.Items[0].Value.Code;
    }
    public static int PeerVector(int x)
    {
        var e = new Envelope<Other>();
        e.Items = new Box<Other>[2];
        e.Items[0] = new Box<Other>(new Other(x));
        return e.Items[0].Value.Code;
    }
    public static int Single(int x)
    {
        var e = new Envelope<Payload>();
        e.Item = new Box<Payload>(new Payload(x));
        return e.Item.Value.Code;
    }
    public static int PeerSingle(int x)
    {
        var e = new Envelope<Other>();
        e.Item = new Box<Other>(new Other(x));
        return e.Item.Value.Code;
    }
    public static int Literal(int x)
    {
        var a = new Tags<int>();
        a.Name = new Box<string>("fixed");
        a.Keys = new Box<int>[] { new Box<int>(x) };
        a.Group = new Box<int[]>(new int[] { ~x });
        GC.Collect();
        return a.Name.Value.Length + a.Keys[0].Value - a.Group.Value[0];
    }
    public static int FixedText(int x)
    {
        var a = new Tags<string>();
        a.Group = new Box<string[]>(new string[] { "word", "record" });
        GC.Collect();
        return x + a.Group.Value[x & 1].Length;
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Box<T> Extract<T>(Tree<T> source)
    {
        var item = source.Items[0];
        source.Items[0] = null;
        source.First = null;
        GC.Collect();
        return item;
    }
    public static int Extracted(int x)
    {
        var a = new Tree<Payload>(new Box<Payload>(new Payload(x)), 1);
        return Extract(a).Value.Code;
    }
    public static int Packed(int x)
    {
        var pair = new Box<Box<int>>(new Box<int>(x));
        GC.Collect();
        return pair.Value.Value;
    }
    public static int PackedArray(int x)
    {
        var channel = new Channel<Box<int>>(new Box<int>(x));
        channel.Value = null;
        GC.Collect();
        return Channel<Box<int>>.Read(channel).Value;
    }
    public static int UnsupportedPair(int x)
    {
        var a = new Unsupported<Other>();
        return a.Field == null ? x : 3;
    }
    public static int Finalized;
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Tree<object> Make()
    {
        var a = new Tree<object>(new Box<object>(new Witness()), 2);
        a.Items[0] = new Box<object>(new Witness());
        a.Items[1] = new Box<object>(new Witness());
        return a;
    }
    private static int Count()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        return Finalized;
    }
    public static int Release(int x)
    {
        Finalized = 0;
        var a = Make();
        int first = Count();
        a.Items[0] = null;
        int second = Count();
        a.First = null;
        int third = Count();
        a.Items = null;
        return first * 1000 + second * 100 + third * 10 + Count();
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Link<object> Cycle()
    {
        var a = new Link<object>(new Witness());
        a.Next = new Link<object>(new Witness());
        a.Next.Next = a;
        return new Link<object>(null) { Next = a };
    }
    public static int Unlink(int x)
    {
        Finalized = 0;
        var root = Cycle();
        int before = Count();
        root.Next = null;
        return before * 10 + Count();
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Tree<object> KeepCopy()
    {
        var root = Make();
        var copy = Tree<object>.Duplicate(root);
        root.First = null;
        root.Items[1] = null;
        root.Items = null;
        return copy;
    }
    public static int ReleaseCopy(int x)
    {
        Finalized = 0;
        var copy = KeepCopy();
        int before = Count();
        copy.Items = null;
        int after = Count();
        copy.First = null;
        return before * 100 + after * 10 + Count();
    }
    private static void Move<T>(T[] from, T[] to, T empty)
    {
        for (int i = 0; i < from.Length; ++i)
        {
            T item = from[i];
            from[i] = empty;
            GC.Collect();
            to[i] = item;
        }
    }
    public static int MoveLocal(int x)
    {
        var src = new Box<Payload>[] { new Box<Payload>(new Payload(x)) };
        var dst = new Box<Payload>[1];
        Move<Box<Payload>>(src, dst, null);
        return src[0] == null ? dst[0].Value.Code : 19;
    }
    public static int MoveText(int x)
    {
        var src = new Box<string>[] { new Box<string>("outer") };
        var dst = new Box<string>[1];
        Move<Box<string>>(src, dst, null);
        return x + dst[0].Value.Length;
    }
    public static int MoveVector(int x)
    {
        var src = new Box<int[]>[] { new Box<int[]>(new int[] { x, ~x }) };
        var dst = new Box<int[]>[1];
        Move<Box<int[]>>(src, dst, null);
        return dst[0].Value[x & 1];
    }
    public static int MoveNested(int x)
    {
        var src = new Channel<Box<Payload>>[] { new Channel<Box<Payload>>(new Box<Payload>(new Payload(x))) };
        var dst = new Channel<Box<Payload>>[1];
        Move<Channel<Box<Payload>>>(src, dst, null);
        return dst[0].Items[0].Value.Code;
    }
    public static int MoveInterface(int x)
    {
        var src = new Box<IItem>[] { new Box<IItem>(new Payload(x)) };
        var dst = new Box<IItem>[1];
        Move<Box<IItem>>(src, dst, null);
        return ((Payload)dst[0].Value).Code;
    }
    public static int PackedLocal(int x)
    {
        var a = new Channel<Box<Payload>>(new Box<Payload>(new Payload(x)));
        var b = new Channel<Box<Other>>(new Box<Other>(new Other(11)));
        a.Value = null;
        b.Items[0] = null;
        GC.Collect();
        return Channel<Box<Payload>>.Read(a).Value.Code + b.Value.Value.Code;
    }
    public static int PackedVector(int x)
    {
        var a = new Channel<Box<int[]>>(new Box<int[]>(new int[] { x }));
        a.Value = null;
        GC.Collect();
        return a.Items[0].Value[0];
    }
    public static int PackedText(int x)
    {
        var c = new Channel<Box<string>>(new Box<string>("tree"));
        GC.Collect();
        return x + c.Value.Value.Length;
    }
    public static int Mixed(int x)
    {
        var t = new Tree<Box<int>>(new Box<Box<int>>(new Box<int>(x)), 1);
        var copy = Tree<Box<int>>.Duplicate(t);
        t.Items[0] = null;
        t.First = null;
        GC.Collect();
        return copy.First.Value.Value;
    }
    public static int RuntimeIdentity(int x)
    {
        object a = new Channel<Box<Payload>>(new Box<Payload>(new Payload(x)));
        if (!(a is Channel<Box<Payload>>) || a is Channel<Box<Other>>) return 1;
        if (a.GetType() != typeof(Channel<Box<Payload>>)) return 2;
        var b = new Channel<Box<int>>[1];
        if (b.GetType().GetElementType() != typeof(Channel<Box<int>>)) return 3;
        return ((Channel<Box<Payload>>)a).Value.Value.Code;
    }
    public static int NestedCovariance(int x)
    {
        var items = new Channel<Box<int>>[] { new Channel<Box<int>>(new Box<int>(x)) };
        object[] array = items;
        try { array[0] = new Channel<Box<string>>(new Box<string>("text")); }
        catch (ArrayTypeMismatchException)
        {
            GC.Collect();
            return items[0].Value.Value;
        }
        return 29;
    }
    public static int Deep(int x)
    {
        var outer = new Box<Box<Box<int>>>(new Box<Box<int>>(new Box<int>(x)));
        return outer.Value.Value.Value;
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Channel<Box<object>> Shared()
    {
        return new Channel<Box<object>>(new Box<object>(new Witness()));
    }
    public static int ReleaseShared(int x)
    {
        Finalized = 0;
        var c = Shared();
        int before = Count();
        c.Value = null;
        int after = Count();
        c.Items[0] = null;
        return before * 100 + after * 10 + Count();
    }
    public static int Field(int x)
    {
        var root = new Registry();
        root.Head = new Box<Payload>(new Payload(x));
        GC.Collect();
        return root.Head.Value.Code;
    }
    public static int PeerField(int x)
    {
        var root = new Registry();
        root.Peer = new Box<Other>(new Other(x));
        GC.Collect();
        return root.Peer.Value.Code;
    }
    public static int FieldArray(int x)
    {
        var root = new Registry();
        root.Items = new Box<Payload>[1];
        root.Items[0] = new Box<Payload>(new Payload(x));
        GC.Collect();
        return root.Items[0].Value.Code;
    }
    public static int PeerArray(int x)
    {
        var root = new Registry();
        root.Others = new Box<Other>[1];
        root.Others[0] = new Box<Other>(new Other(x));
        GC.Collect();
        return root.Others[0].Value.Code;
    }
    public static int Frozen(int x)
    {
        var snap = new Snapshot(x);
        GC.Collect();
        return snap.Item == snap.Items[0] ? snap.Items[0].Value.Code : 7;
    }
    public static int Change(int x)
    {
        var snap = new Snapshot(x);
        snap.Mutable = new Box<Other>(new Other(~x));
        GC.Collect();
        return snap.Mutable.Value.Code - snap.Item.Value.Code;
    }
    public static int NestedField(int x)
    {
        var root = new Registry();
        root.Nested = new Box<Box<int>>(new Box<int>(x));
        var copy = Registry.Copy(root);
        root.Nested = null;
        GC.Collect();
        return copy.Nested.Value.Value;
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Registry Pending()
    {
        var root = new Registry();
        root.Chain = new Link<object>(new Witness());
        root.Chain.Next = root.Chain;
        root.Pending = new Box<object>[] { new Box<object>(new Witness()) };
        return root;
    }
    public static int ReleasePlain(int x)
    {
        Finalized = 0;
        var root = Pending();
        int before = Count();
        root.Chain = null;
        int after = Count();
        root.Pending[0] = null;
        return before * 100 + after * 10 + Count();
    }
    private static Registry Saved;
    public static int Publish(int x)
    {
        var root = new Registry();
        root.Nested = new Box<Box<int>>(new Box<int>(x));
        root.Items = new Box<Payload>[] { new Box<Payload>(new Payload(~x)) };
        Saved = root;
        return x;
    }
    public static int Restore(int x)
    {
        GC.Collect();
        return Saved.Items[0].Value.Code + (Saved.Nested.Value.Value >> 3) + x;
    }
    public static int Forget(int x)
    {
        Saved = null;
        GC.Collect();
        return Saved == null ? x : 43;
    }
"""


def source():
    calls = "".join(f"        Write({n});\n" for n in re.findall(r"public static int (\w+)\(int x\)", SOURCE))
    return SOURCE + "    public static void Main()\n    {\n" + calls + "    }\n}\n"


def bad_images(caller, out, methods):
    image = caller.read_bytes()
    # The donor and receiver always use an existing token of the same table.
    # Offsets and exact IL from Roslyn are checked before changing four bytes.
    for name, target, donor, at, source_at, op, table in (
            ("receiver", "Single", "PeerSingle", 22, 22, 0x7b, 0x0a),
            ("array", "Vector", "PeerVector", 7, 7, 0x8d, 0x1b),
            ("method", "MoveLocal", "MoveInterface", 30, 29, 0x28, 0x2b),
            ("plain", "Field", "PeerField", 17, 17, 0x7d, 0x04),
            ("plain_array", "FieldArray", "PeerArray", 12, 12, 0x7d, 0x04),
            ("readonly", "Change", "Frozen", 20, 13, 0x7d, 0x04),
            ("nested", "PackedArray", "PackedLocal", 13, 36, 0x7d, 0x0a)):
        code, other = methods[target], methods[donor]
        # Use the FieldDef operand of the snapshot's readonly load in a store.
        donor_op = 0x7b if name == "readonly" else op
        require(code[at] == op and other[source_at] == donor_op and image.count(code) == 1,
                "ambiguous IL in " + target)
        old = code[at + 1:at + 5]
        new = other[source_at + 1:source_at + 5]
        require(old != new and old[3] == new[3] == table, "token in " + target)
        output = out / (name + ".dll")
        output.write_bytes(image.replace(code, code[:at + 1] + new + code[at + 5:]))
        yield name, output, target, donor, 12 if name == "array" else at


def check_trace(label, events, managed, caller, move):
    calls = Counter((r[4], r[0], r[2]) for r in events)
    times = len(INPUTS)
    require(calls["Entry::Reverse", "Entry::Reverse", "10079"] == 9 * times, label + " live links")
    require(calls["Entry::Extracted", "Entry::Extract", "10079"] == times, label + " returned temporary")
    # The audit hook tracks call sites. Inspect Roslyn's actual Move body
    # independently for the typed element instructions around that site.
    require(move[6] == 0xa3 and move[15] == move[28] == 0xa4 and
            move[7:11] == move[16:20] == move[29:33] and move[10] == 0x1b and
            move[11:15] == bytes.fromhex("0b020604") and move[20] == 0x28 and
            move[25:28] == bytes.fromhex("030607"), "Move body")
    token = f"{int.from_bytes(move[21:25], 'little'):08X}"
    for name in ("MoveLocal", "MoveText", "MoveVector", "MoveNested", "MoveInterface"):
        ops = [r[1:4] for r in events if r[4] == "Entry::" + name and r[0] == "Entry::Move"]
        require(ops == [["IL_0014", "28", token], ["IL_0014", "10079", "00000000"]] * times,
                label + " live value in " + name)
    for name in ("Alias", "Mixed", "ReleaseCopy"):
        require(calls["Entry::" + name, "Tree`1::Duplicate", "1004E"] == times, label + " clone " + name)
    require(calls["Entry::NestedField", "Registry::Copy", "1004E"] == times, label + " plain clone")
    require(calls["Entry::Restore", "Entry::Restore", "10079"] == times, label + " saved object")
    # Each number is the count of newly unreachable witnesses after a collection.
    for name, stages in (("Release", [0, 1, 1, 1]), ("Unlink", [0, 2]),
                         ("ReleaseCopy", [1, 1, 1]), ("ReleaseShared", [0, 0, 1]),
                         ("ReleasePlain", [0, 1, 1])):
        observed = [r[2] for r in events if r[4] == "Entry::" + name and
                    ((r[0] == "Entry::Count" and r[2] in ("10079", "1007A")) or
                     (r[0] == "Witness::Finalize" and r[2] == "80"))]
        expected = [op for n in stages for op in (["10079", "1007A"] + ["80"] * n)]
        require(observed == expected * times, label + " lifetime " + name)
    rows = [line.split("\t") for line in managed.read_text().splitlines()]
    if label == "isolated":
        require(not rows, "unexpected isolated managed calls")
        return
    sha = digest(caller)
    require(all(len(row) == 9 and row[1] == sha and
                row[5:8] == [CORE, "060009E2", "System.String::get_Length"] for row in rows), label + " core target")
    names = ("Tail", "Text", "Alias", "Literal", "FixedText", "MoveText", "PackedText")
    expected = [("Entry::" + name, edge) for name in names for _ in INPUTS for edge in ("enter", "return")]
    require([(row[0], row[-1]) for row in rows] == expected, label + " original String.Length calls")


def refused(answers, code):
    return [(2147483647 if v == -2147483648 else -2147483648, code) for v in answers]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    opts = parser.parse_args()
    out = opts.out.resolve()
    out.mkdir(parents=True)
    images = framework(opts.runtime.resolve())
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
    caller = build(out / "caller", "ClosedFieldGraphs", source(),
                   "<OutputType>Exe</OutputType><LangVersion>14</LangVersion>"
                   "<UseSharedCompilation>false</UseSharedCompilation></PropertyGroup>")
    reference = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                               capture_output=True, check=True, cwd=out, timeout=90)
    (out / "oracle.tsv").write_bytes(reference.stdout)
    (out / "bodies.tsv").write_bytes(reference.stderr)
    values = {r[0]: list(map(int, r[1:])) for r in (s.split("\t") for s in reference.stdout.decode().splitlines())}
    methods = {k: bytes.fromhex(v) for k, v in (s.split("\t") for s in reference.stderr.decode().splitlines())}
    move = methods.pop("Move")
    require(len(values) == 49 and values.keys() == methods.keys() and
            all(len(row) == len(INPUTS) for row in values.values()), "oracle shape")
    for name, count in (("Release", 123), ("Unlink", 2), ("ReleaseCopy", 123), ("ReleaseShared", 1),
                        ("ReleasePlain", 12)):
        require(values[name] == [count] * len(INPUTS), "witness reachability in reference " + name)
    variants = list(bad_images(caller, out, methods))
    for label, deps in (("isolated", []), ("loaded", images)):
        actual, events, managed = invoke(opts.hosts.resolve(), out, label, deps, caller, values)
        for name, answers in values.items():
            expected = [(v, 0) for v in answers]
            if name in ("UnsupportedPair", "Deep"):
                expected = refused(answers, 5)
                require(not any(r[4] == "Entry::" + name for r in events), label + " dispatched " + name)
            require([actual[name, x] for x in INPUTS] == expected, label + " " + name)
        check_trace(label, events, managed, caller, move)
        for kind, dll, bad, good, at in variants:
            selected = {name: values[name] for name in (bad, good, "Direct")}
            result, trace, linked = invoke(opts.hosts.resolve(), out, label + "_" + kind, deps, dll, selected)
            log = (out / f"{label}_{kind}.priority_plain.log").read_text(encoding="utf-8")
            require(log.count(f" IL_{at:04X}: ") == len(INPUTS), label + " wrong failure site " + bad)
            require(not linked.stat().st_size and not any(r[4] == "Entry::" + bad for r in trace),
                    label + " bad dispatch " + bad)
            for name, answers in selected.items():
                expected = refused(answers, 3) if name == bad else [(v, 0) for v in answers]
                require([result[name, x] for x in INPUTS] == expected, label + " mutation " + name)
        print(label, "PASS 235 matched, 10 unsupported, 35 invalid, 70 adjacent rows")


if __name__ == "__main__":
    main()
