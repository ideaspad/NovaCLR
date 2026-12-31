using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace Cells;

public static class Cases
{
    [InlineArray(4)]
    private struct Ring<T> { private T item; }
    private struct Pair { public Node A, B; public int Tag; }
    private struct Envelope { public int Head; public Ring<int> Values; public int Tail; }
    private struct NotInline { public int Value; }
    private sealed class Node { public int Value; }

    private static ref T First<T>(ref Ring<T> box) => ref Unsafe.As<Ring<T>, T>(ref box);
    private static ref T At<T>(ref Ring<T> box, int i) => ref Unsafe.Add(ref Unsafe.As<Ring<T>, T>(ref box), i);
    private static ref long Hidden(ref Ring<object> box) => ref Unsafe.As<Ring<object>, long>(ref box);
    private static ref int Wrong(ref Ring<uint> box) => ref Unsafe.As<Ring<uint>, int>(ref box);
    private static ref int Ordinary(ref NotInline box) => ref Unsafe.As<NotInline, int>(ref box);
    private static Span<int> Project(ref Ring<int> box, int n) =>
        MemoryMarshal.CreateSpan(ref Unsafe.As<Ring<int>, int>(ref box), n);

    public static int Aliases()
    {
        Ring<int> box = default;
        box[0] = 47;
        ref int alias = ref box[3];
        alias = box[0] + 29;
        return box[3];
    }
    public static int Independent()
    {
        Ring<int> box = default;
        First(ref box) = 82;
        At(ref box, 2) = -13;
        return box[0] + box[2];
    }
    public static int Nested()
    {
        Ring<Pair> box = default;
        box[1].A = new Node { Value = 5 };
        box[1].B = new Node { Value = 7 };
        box[1].Tag = 13;
        GC.Collect();
        return box[1].A.Value + box[1].B.Value + box[1].Tag;
    }
    public static int Copy()
    {
        Ring<Node> left = default;
        left[2] = new Node { Value = 31 };
        Ring<Node> right = left;
        left[2] = null;
        GC.Collect();
        return left[2] == null ? right[2].Value : -1;
    }
    public static int Neighbors()
    {
        Envelope packet = default;
        packet.Head = 1337;
        packet.Tail = 409;
        packet.Values[3] = 99;
        return packet.Head + packet.Tail + packet.Values[3];
    }
    public static int Mutable()
    {
        Ring<int> box = default;
        Span<int> data = box;
        return data.Length;
    }
    public static int Immutable()
    {
        Ring<object> box = default;
        ReadOnlySpan<object> data = box;
        return data.Length;
    }
    public static int Crop()
    {
        Ring<int> box = default;
        return Project(ref box, 3).Length;
    }
    public static int TooLong()
    {
        Ring<int> box = default;
        return Project(ref box, 5).Length;
    }
    public static int Mismatched()
    {
        Ring<uint> box = default;
        return Wrong(ref box);
    }
    public static int HideReference()
    {
        Ring<object> box = default;
        return (int)Hidden(ref box);
    }
    public static int MissingLayout()
    {
        NotInline box = new NotInline { Value = 59 };
        return Ordinary(ref box);
    }
    public static int Past()
    {
        Envelope packet = default;
        packet.Tail = 81;
        At(ref packet.Values, 4) = 9;
        return packet.Tail;
    }
}
