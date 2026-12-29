using System;
using System.Collections.Generic;
using System.Reflection;
using System.Reflection.Emit;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

public enum Tag : short { None, One }
public struct Empty { }
public struct Plain { public byte A; public int B; public long C; public static int Ignore; }
[StructLayout(LayoutKind.Sequential, Pack = 1)]
public struct Packed { public byte A; public int B; public char C; public bool D; public Tag E; }
[StructLayout(LayoutKind.Sequential, Pack = 2)]
public struct Nested { public byte Header; public Packed P; public Plain Tail; }
[StructLayout(LayoutKind.Explicit, Size = 17)]
public struct Union
{
    [FieldOffset(0)] public double Number;
    [FieldOffset(0)] public long Bits;
    [FieldOffset(10)] public float Tail;
    [FieldOffset(10)] public uint TailBits;
}
public struct Leaf { public int Code; public object? Item; }
public struct Tree
{
    public Leaf Child;
    public byte Tag;
    public string? Text;
    public int[]? Items;
    public long Length;
    public int Count;
}
[StructLayout(LayoutKind.Explicit)]
public struct ExplicitRefs
{
    [FieldOffset(0)] public int Code;
    [FieldOffset(8)] public object? Item;
    [FieldOffset(16)] public Leaf Child;
}
public struct SameSize { public int Code; public object? Item; }
public struct Word { public nint Address; public ushort Flags; }
public struct Generic<T> { public T Value; }
[InlineArray(3)] public struct Inline { private int first; }
public struct Pair
{
    public int X { get; set; }
    public int Y { get; set; }
    public Pair(int x, int y) => (X, Y) = (x, y);
}
public struct OtherPair { public int X; public int Y; }
[StructLayout(LayoutKind.Sequential, Pack = 1)]
public struct Holder { public short Head; public Pair P; public byte Tail; }
public struct Envelope { public Holder Nested; public Pair Other; }
[StructLayout(LayoutKind.Sequential, Size = 262144)]
public struct Large { public int Code; }
[StructLayout(LayoutKind.Explicit, Size = 12)]
public struct Overlap
{
    [FieldOffset(0)] public Pair Left;
    [FieldOffset(4)] public Pair Right;
    [FieldOffset(0)] public OtherPair Alternate;
}
public struct EmptyHolder { public byte Before; public Empty Middle; public byte After; }
[StructLayout(LayoutKind.Sequential, Pack = 1)]
public struct Narrow
{
    public sbyte I1;
    public byte U1;
    public short I2;
    public ushort U2;
    public char Letter;
    public uint U4;
}
[StructLayout(LayoutKind.Sequential, Pack = 1)]
public struct Wide
{
    public byte Prefix;
    public long Signed;
    public ulong Unsigned;
    public float Single;
    public double Double;
    public byte Suffix;
}
public struct WideHolder { public byte Tag; public Wide Nested; }
public struct NativeHolder { public Word Nested; }
public sealed class Payload { public int Code; }
public struct References
{
    public Action? Callback;
    public Payload? Target;
    public Tree Data;
}
public struct ExplicitHolder { public ExplicitRefs Nested; }
public struct UnsupportedArray { public string[]? Items; }

static class Program
{
    private const BindingFlags Fields = BindingFlags.Instance | BindingFlags.Public |
        BindingFlags.NonPublic | BindingFlags.DeclaredOnly;

    // Both addresses refer to the same local. No call or GC safepoint in between.
    private static int Offset(Type type, FieldInfo field)
    {
        var method = new DynamicMethod("Offset", typeof(int), Type.EmptyTypes);
        var il = method.GetILGenerator();
        var local = il.DeclareLocal(type);
        il.Emit(OpCodes.Ldloca, local);
        il.Emit(OpCodes.Ldflda, field);
        il.Emit(OpCodes.Conv_I);
        il.Emit(OpCodes.Ldloca, local);
        il.Emit(OpCodes.Conv_I);
        il.Emit(OpCodes.Sub);
        il.Emit(OpCodes.Conv_I4);
        il.Emit(OpCodes.Ret);
        return method.CreateDelegate<Func<int>>()();
    }

    private static void Roots(Type type, int start, SortedSet<int> roots)
    {
        if (!type.IsValueType)
            roots.Add(start);
        else if (!type.IsPrimitive && !type.IsEnum)
            foreach (var field in type.GetFields(Fields))
                Roots(field.FieldType, start + Offset(type, field), roots);
    }

    private static void Inspect<T>() where T : struct
    {
        var type = typeof(T);
        var roots = new SortedSet<int>();
        Roots(type, 0, roots);
        if ((roots.Count > 0) != RuntimeHelpers.IsReferenceOrContainsReferences<T>())
            throw new Exception("Reference map mismatch");
        var fields = type.GetFields(Fields);
        Console.Write($"{type.Name} {type.MetadataToken} {Unsafe.SizeOf<T>()} {fields.Length}");
        foreach (var field in fields)
            Console.Write($" {field.MetadataToken} {Offset(type, field)}");
        Console.Write($" {roots.Count}");
        foreach (var offset in roots)
            Console.Write($" {offset}");
        Console.WriteLine();
    }

    private static string Failure(Action action)
    {
        try { action(); }
        catch (Exception error) { return error.GetType().FullName!; }
        throw new InvalidOperationException("Expected an array operation to fail");
    }

    private static void Arrays(References source)
    {
        var empty = new References[0];
        var entries = new References[65];
        ref var first = ref entries[0];
        ref var last = ref entries[^1].Data.Child;
        Console.WriteLine($"{empty.Length} {entries.Length} {last.Code} " +
            $"{(last.Item is null && first.Target is null && first.Data.Items is null ? 1 : 0)}");
        first = source;
        entries[^1] = first;
        var snapshot = entries[^1];
        last.Code = -64;
        first.Data.Items![0] = 234;
        Console.WriteLine($"{first.Data.Child.Code} {last.Code} {snapshot.Data.Child.Code} " +
            $"{(ReferenceEquals(first.Target, last.Item) ? 1 : 0)} {snapshot.Data.Items![0]}");
        entries[^1] = default;
        Console.WriteLine($"{last.Code} {(last.Item == null ? 1 : 0)} " +
            $"{(entries[^1].Target == null && entries[^1].Callback == null ? 1 : 0)} " +
            $"{(ReferenceEquals(first.Target, snapshot.Data.Child.Item) ? 1 : 0)}");
        entries[^1] = snapshot;
        Console.WriteLine($"{last.Code} {(ReferenceEquals(last.Item, snapshot.Target) ? 1 : 0)}");
        int below = -1;
        References[]? missing = null;
        Console.WriteLine(Failure(() => _ = new References[below]));
        Console.WriteLine(Failure(() => _ = missing!.Length));
        Console.WriteLine(Failure(() => _ = missing![below]));
        Console.WriteLine(Failure(() => _ = empty[0]));
        Console.WriteLine(Failure(() => _ = entries[below]));
        Console.WriteLine(Failure(() => _ = entries[entries.Length]));
    }

    public static void Main(string[] args)
    {
        if (IntPtr.Size != 8) throw new PlatformNotSupportedException();
        Console.Error.WriteLine($"Microsoft .NET {Environment.Version}, x64");
        Inspect<Tag>();
        Inspect<Empty>();
        Inspect<Plain>();
        Inspect<Packed>();
        Inspect<Nested>();
        Inspect<Union>();
        Inspect<Leaf>();
        Inspect<Tree>();
        Inspect<ExplicitRefs>();
        Inspect<SameSize>();
        Inspect<Word>();
        Inspect<Pair>();
        Inspect<OtherPair>();
        Inspect<Holder>();
        Inspect<Envelope>();
        Inspect<Large>();
        Inspect<Overlap>();
        Inspect<EmptyHolder>();
        Inspect<Narrow>();
        Inspect<Wide>();
        Inspect<WideHolder>();
        Inspect<NativeHolder>();
        Inspect<References>();
        Inspect<ExplicitHolder>();
        Inspect<UnsupportedArray>();
        var leaf = new Leaf { Code = -15, Item = new object() };
        var other = leaf;
        bool same = ReferenceEquals(leaf.Item, other.Item);
        leaf.Code++;
        leaf.Item = null;
        Console.WriteLine($"{leaf.Code} {other.Code} {(same && other.Item != null ? 1 : 0)}");
        var envelope = new Envelope();
        ref Pair alias = ref envelope.Nested.P;
        alias = new Pair(int.MinValue, -27);
        envelope.Nested.Head = -2;
        envelope.Nested.Tail = 251;
        var clone = envelope;
        object boxed = alias;
        alias.Y++;
        Console.WriteLine($"{clone.Nested.P.X} {clone.Nested.P.Y} {envelope.Nested.P.Y} " +
            $"{((Pair)boxed).Y} {envelope.Nested.Head} {envelope.Nested.Tail}");
        envelope = default;
        Console.WriteLine($"{alias.X} {alias.Y}");
        var overlap = new Overlap { Left = new Pair(1, 2) };
        overlap.Right.Y = 3;
        var snapshot = overlap.Left;
        overlap.Right = snapshot;
        Console.WriteLine($"{overlap.Left.X} {overlap.Left.Y} {overlap.Right.X} {overlap.Right.Y}");
        overlap.Right = new Pair(4, 5);
        snapshot = overlap.Right;
        overlap.Left = snapshot;
        Console.WriteLine($"{overlap.Left.X} {overlap.Left.Y} {overlap.Right.X} {overlap.Right.Y}");
        var empty = new EmptyHolder { Before = 255, After = 123 };
        empty.Middle = default;
        Console.WriteLine($"{empty.Before} {empty.After}");
        foreach (int n in new[] { int.MinValue, -32769, -129, -1, 0, 127, 128, 255,
                                  32767, 32768, 65535, int.MaxValue })
        {
            unchecked
            {
                var value = new Narrow {
                    I1 = (sbyte)n, U1 = (byte)n, I2 = (short)n, U2 = (ushort)n,
                    Letter = (char)n, U4 = (uint)n
                };
                Console.WriteLine($"{n} {value.I1} {value.U1} {value.I2} {value.U2} " +
                                  $"{(int)value.Letter} {(int)value.U4}");
            }
        }
        foreach (ulong bits in new ulong[] {
            0, 1, 0x8000000000000000, 0x80000000, 0x7fffffffffffffff, ulong.MaxValue,
            0x7ff000007f800000, 0xfff00000ff800000, 0x7ff800047fc00123, 0xfff81234ffc56789,
            0x7ff0000000000000, 0xfff0000000000000, 0x0123456789abcdef
        })
        {
            var holder = new WideHolder {
                Nested = new Wide {
                    Prefix = 0x12, Signed = unchecked((long)bits), Unsigned = ~bits,
                    Single = BitConverter.UInt32BitsToSingle(unchecked((uint)bits)),
                    Double = BitConverter.UInt64BitsToDouble(bits), Suffix = 0x34
                }
            };
            var saved = holder.Nested;
            holder = default;
            Console.WriteLine($"{bits} {saved.Prefix} {unchecked((ulong)saved.Signed)} " +
                $"{saved.Unsigned} {BitConverter.SingleToUInt32Bits(saved.Single)} " +
                $"{BitConverter.DoubleToUInt64Bits(saved.Double)} {saved.Suffix}");
            var overlay = new Union { Number = saved.Double, Tail = saved.Single };
            Console.WriteLine($"{unchecked((ulong)overlay.Bits)} {overlay.TailBits}");
            overlay.Bits = unchecked((long)~bits);
            overlay.TailBits = unchecked((uint)~bits);
            Console.WriteLine($"{BitConverter.DoubleToUInt64Bits(overlay.Number)} " +
                              $"{BitConverter.SingleToUInt32Bits(overlay.Tail)}");
        }
        var payload = new Payload();
        Action callback = static () => { };
        var references = new References {
            Callback = callback,
            Target = payload,
            Data = new Tree {
                Child = new Leaf { Code = 42, Item = payload }, Text = "text", Items = [10]
            }
        };
        ref var child = ref references.Data.Child;
        object boxedReferences = references;
        var savedChild = child;
        references.Data.Items[0] = 91;
        child.Code++;
        child.Item = references.Data.Text;
        var copy = (References)boxedReferences;
        Console.WriteLine($"{child.Code} {savedChild.Code} {copy.Data.Child.Code} " +
            $"{(ReferenceEquals(child.Item, references.Data.Text) ? 1 : 0)} " +
            $"{(ReferenceEquals(savedChild.Item, payload) ? 1 : 0)} " +
            $"{(ReferenceEquals(copy.Data.Child.Item, copy.Target) ? 1 : 0)} " +
            $"{(ReferenceEquals(copy.Callback, callback) ? 1 : 0)} " +
            $"{(ReferenceEquals(copy.Data.Items, references.Data.Items) ? 1 : 0)} " +
            $"{copy.Data.Items![0]}");
        references.Data = default;
        Console.WriteLine($"{child.Code} {(child.Item == null ? 1 : 0)} " +
            $"{(references.Data.Text == null && references.Data.Items == null ? 1 : 0)} " +
            $"{(ReferenceEquals(references.Target, payload) ? 1 : 0)}");
        references = default;
        Console.WriteLine($"{(references.Target == null && references.Callback == null ? 1 : 0)} " +
            $"{(ReferenceEquals(copy.Target, payload) && ReferenceEquals(copy.Data.Text, "text") ? 1 : 0)}");
        Arrays(copy);
        using var steps = new System.IO.StreamWriter(args[0]);
        var escape = typeof(ArrayCalls).GetMethod(nameof(ArrayCalls.Escape))!;
        var il = escape.GetMethodBody()!.GetILAsByteArray()!;
        if (il.Length < 11 || il[0] != 0x17 || il[1] != 0x8d || il[6] != 0x80)
            throw new InvalidOperationException("Expected ldc.i4.1, newarr, stsfld in Escape");
        steps.WriteLine($"{escape.MetadataToken} 6");
        foreach (int x in new[] { int.MinValue, -17, 0, 42, int.MaxValue })
        foreach (int y in new[] { int.MinValue, -1, 0, 123, int.MaxValue })
        {
            steps.WriteLine($"{x} {y} {ArrayCalls.Publish(x, y)} {ArrayCalls.Change(y, x)} " +
                              $"{ArrayCalls.Observe(x, y)} {ArrayCalls.Observe(y, x)}");
        }
    }
}
