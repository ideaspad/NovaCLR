using System;
using System.Runtime.CompilerServices;

internal struct Cell
{
    internal int Bits;
    public override bool Equals(object other) => other is Cell cell && cell.Bits == Bits;
    public override int GetHashCode() => (Bits ^ 43) + 13;
    public override string ToString() => Bits > 1 ? "ab" : "cd";
}

internal struct Cursor
{
    internal int Bits;
    public override int GetHashCode() => unchecked(++Bits * 3);
    public override string ToString() => Bits < 0 ? null : "tag";
}

internal sealed class Payload
{
    internal readonly int Id;
    internal Payload(int id) => Id = id;
}

internal struct Guard
{
    internal Payload Item;
    public override int GetHashCode()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        if (Item.Id < 0) throw new InvalidOperationException();
        return Item.Id ^ 19;
    }
}

internal struct Stamp<T> where T : struct
{
    internal T Item;
    internal int Bits;
    internal static int Seed;

    public override int GetHashCode()
    {
        Bits += 3;
        return (Bits ^ Seed) - 5;
    }

    public override bool Equals(object other) => other is Stamp<T> same && same.Bits == Bits;
    public override string ToString() => Bits >= 0 ? "tag" : "other";
}

namespace Schedule
{
    internal struct Coordinates
    {
        internal int X;
        internal int Y;
    }

    internal struct Other
    {
        internal int X;
        internal int Y;
    }

    internal struct Packed
    {
        internal byte A;
        internal byte B;
        internal short C;
        internal int D;
        internal long E;
    }

    internal struct Tick
    {
        internal int Count;
    }

    internal struct Tail
    {
        internal byte A;
        internal byte B;
        internal byte C;
    }

    internal struct Block
    {
        internal long A;
        internal long B;
        internal long C;
        internal long D;
    }

    internal struct Pair<T> where T : struct
    {
        internal T Left;
        internal T Right;
    }
}

public static class NullableObject
{
    public static int LiveHash(int x)
    {
        Cell? a = new Cell { Bits = x };
        return a.GetHashCode();
    }

    public static int NoHash(int x)
    {
        Cell? a = null;
        return a.GetHashCode();
    }

    public static int LiveEq(int x)
    {
        Cell? a = new Cell { Bits = x };
        return a.Equals(new Cell { Bits = 1 }) ? 19 : -4;
    }

    public static int NoEq(int x)
    {
        Cell? a = null;
        return a.Equals(x == 0 ? null : new Cell { Bits = x }) ? 1 : 0;
    }

    public static int LiveText(int x)
    {
        Cell? a = new Cell { Bits = x };
        return a.ToString()[0];
    }

    public static int NoText(int x)
    {
        Cell? a = null;
        return a.ToString().Length;
    }

    public static int Different(int x)
    {
        Cell? a = new Cell { Bits = x };
        return a.Equals(null) || a.Equals(new Cursor { Bits = x }) ? -1 : x ^ 17;
    }

    public static int NullText(int x)
    {
        Cursor? a = new Cursor { Bits = x };
        return a.ToString() == null ? 29 : 31;
    }

    public static int Mutation(int x)
    {
        Cursor? a = new Cursor { Bits = x };
        var copy = a;
        int first = a.GetHashCode();
        int second = a.GetHashCode();
        return first + second + a.Value.Bits - copy.Value.Bits;
    }

    public static int Shared(int x)
    {
        Cell? a = new Cell { Bits = x };
        Cursor? b = new Cursor { Bits = ~x };
        return a.GetHashCode() + b.GetHashCode();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Hash<T>(T? value) where T : struct => value.GetHashCode();

    public static int Generic(int x)
    {
        Cell? a = new Cell { Bits = x };
        Cursor? b = new Cursor { Bits = ~x };
        return Hash(a) ^ Hash(b) ^ Hash<Cell>(null);
    }

    public static int Unwind(int x)
    {
        Guard? a = new Guard { Item = new Payload(x) };
        int result, observed;
        try { result = a.GetHashCode(); }
        catch (InvalidOperationException) { result = x ^ 37; }
        finally { observed = a.Value.Item.Id ^ 47; }
        return result + observed;
    }

    public static int ClosedLive(int x)
    {
        Stamp<int>.Seed = 43;
        Stamp<int>? value = new Stamp<int> { Item = ~x, Bits = x };
        return value.GetHashCode();
    }

    public static int ClosedEmpty(int x)
    {
        Stamp<int>? value = null;
        return value.GetHashCode();
    }

    public static int ClosedSame(int x)
    {
        Stamp<int>? a = new Stamp<int> { Bits = x };
        return a.Equals(new Stamp<int> { Bits = 1 }) ? 19 : -4;
    }

    public static int ClosedWrong(int x)
    {
        Stamp<int>? a = new Stamp<int> { Bits = x };
        return a.Equals(new Stamp<uint> { Bits = x }) ? 19 : -4;
    }

    public static int ClosedText(int x)
    {
        Stamp<int>? value = new Stamp<int> { Bits = x };
        return value.ToString().Length;
    }

    public static int ClosedShared(int x)
    {
        Stamp<int>.Seed = 11;
        Stamp<uint>.Seed = 37;
        Stamp<int>? a = new Stamp<int> { Bits = x };
        Stamp<uint>? b = new Stamp<uint> { Bits = x };
        return a.GetHashCode() + 2 * b.GetHashCode();
    }

    public static int ClosedGeneric(int x)
    {
        Stamp<int>.Seed = 19;
        Stamp<long>.Seed = 41;
        Stamp<int>? a = new Stamp<int> { Bits = x };
        Stamp<long>? b = new Stamp<long> { Bits = x };
        return Hash(a) + 3 * Hash(b) + Hash<Stamp<int>>(null);
    }

    public static int ClosedMutate(int x)
    {
        Stamp<int>.Seed = 7;
        Stamp<int>? value = new Stamp<int> { Bits = x };
        var copy = value;
        int first = value.GetHashCode();
        int second = value.GetHashCode();
        return first + second + value.Value.Bits - copy.Value.Bits;
    }

    internal struct Nested
    {
        internal int Count;
        public override int GetHashCode() => Count + 31;
        public string ToString(int radix) => "overload";
    }

    private static int Fold(string text)
    {
        int code = text.Length;
        for (int i = 0; i < text.Length; ++i) code = unchecked(code * 31 + text[i]);
        return code;
    }

    private static int Render<T>(T? value) where T : struct => Fold(value.ToString());

    public static int Inherited(int x)
    {
        Schedule.Tick? value = new Schedule.Tick { Count = x };
        return Fold(value.ToString());
    }

    public static int InheritedEmpty(int x)
    {
        Schedule.Tick? value = null;
        return Fold(value.ToString());
    }

    public static int InheritedMixed(int x)
    {
        Schedule.Tick? value = x > 0 ? new Schedule.Tick { Count = x } : null;
        return Render(value) + Render<Nested>(new Nested { Count = x });
    }

    public static int InheritedClosed(int x)
    {
        Schedule.Pair<int>? signed = new Schedule.Pair<int> { Left = x, Right = x + 1 };
        Schedule.Pair<uint>? unsigned = new Schedule.Pair<uint> { Left = (uint)x, Right = (uint)x + 1 };
        return Fold(signed.ToString()) + 3 * Fold(unsigned.ToString());
    }

    public static int InheritedReuse(int x)
    {
        Guard? value = new Guard { Item = new Payload(x) };
        string first = value.ToString();
        string second = value.ToString();
        GC.Collect();
        GC.WaitForPendingFinalizers();
        string third = value.ToString();
        string fourth = value.ToString();
        if (!ReferenceEquals(first, second) || !ReferenceEquals(third, fourth) ||
            ReferenceEquals(first, third) || ReferenceEquals(first, "Guard")) return -7;
        return value.Value.Item.Id + Fold(third);
    }

    public static int DefaultSame(int x)
    {
        Schedule.Coordinates? value = new Schedule.Coordinates { X = x, Y = ~x };
        object other = new Schedule.Coordinates { X = x, Y = ~x };
        return value.Equals(other) ? x + 2 : -1;
    }

    public static int DefaultFirst(int x)
    {
        Schedule.Coordinates? value = new Schedule.Coordinates { X = x, Y = x + 1 };
        return value.Equals(new Schedule.Coordinates { X = x + 256, Y = x + 1 }) ? 7 : x - 3;
    }

    public static int DefaultLast(int x)
    {
        Schedule.Coordinates? value = new Schedule.Coordinates { X = x, Y = x + 1 };
        return value.Equals(new Schedule.Coordinates { X = x, Y = x - 1 }) ? 8 : x;
    }

    public static int DefaultWrong(int x)
    {
        Schedule.Coordinates? value = new Schedule.Coordinates { X = x, Y = x };
        return value.Equals(new Schedule.Other { X = x, Y = x }) ? -1 : x + 5;
    }

    public static int DefaultEmpty(int x)
    {
        Schedule.Coordinates? value = null;
        return value.Equals(null) ? x + 2 : x - 3;
    }

    public static int DefaultNull(int x)
    {
        Schedule.Coordinates? value = new Schedule.Coordinates { X = x };
        return value.Equals(null) ? x + 2 : x - 3;
    }

    public static int DefaultRepeat(int x)
    {
        Schedule.Tick? value = new Schedule.Tick { Count = x };
        return (value.Equals(new Schedule.Tick { Count = x }) ? 23 : 13)
             + (value.Equals(new Schedule.Tick { Count = 0 }) ? 7 : 0);
    }

    private static int Check<T>(T? value, object other) where T : struct => value.Equals(other) ? 17 : 11;

    public static int DefaultGeneric(int x)
    {
        Schedule.Coordinates? value = new Schedule.Coordinates { X = x, Y = x };
        return Check(value, new Schedule.Coordinates { X = x, Y = x })
             + Check(value, new Schedule.Coordinates { X = x + 1, Y = x });
    }

    public static int DefaultNumber(int x)
    {
        Schedule.Tick? value = new Schedule.Tick { Count = x };
        return value.Equals(x) ? 12 : 9;
    }

    public static int DefaultWidths(int x)
    {
        Schedule.Packed? value = new Schedule.Packed { A = 3, B = 19, C = (short)x, D = x, E = x };
        return (value.Equals(new Schedule.Packed { A = 3, B = 19, C = (short)x, D = x, E = x }) ? 32 : 0)
             + (value.Equals(new Schedule.Packed { A = 3, B = 19, C = (short)x, D = x, E = x + (1L << 59) }) ? 3 : 0);
    }

    // Hash codes are process-local. Compare relationships, including two
    // independently boxed equal values, without assuming a seed or uniqueness.
    public static int HashEmpty(int x)
    {
        Schedule.Coordinates? empty = null;
        return empty.GetHashCode() + x;
    }

    public static int HashRepeat(int x)
    {
        Schedule.Tick? value = new Schedule.Tick { Count = x };
        return value.GetHashCode() == value.GetHashCode() ? x : -9;
    }

    public static int HashSame(int x)
    {
        Schedule.Coordinates? first = new Schedule.Coordinates { X = x, Y = ~x };
        Schedule.Coordinates? second = new Schedule.Coordinates { X = x, Y = ~x };
        return first.Equals(second.Value) && first.GetHashCode() == second.GetHashCode() ? x : -5;
    }

    public static int HashMixed(int x)
    {
        Schedule.Packed? first = new Schedule.Packed { A = 1, B = 2, C = (short)x, D = x, E = x };
        Schedule.Packed? second = new Schedule.Packed { A = 1, B = 2, C = (short)x, D = x, E = x };
        int before = first.GetHashCode();
        GC.Collect();
        GC.WaitForPendingFinalizers();
        return before == second.GetHashCode() ? ~x : -2;
    }

    public static int HashTail(int x)
    {
        Schedule.Tail? value = new Schedule.Tail { A = 1, B = 2, C = (byte)x };
        return value.GetHashCode() == value.GetHashCode() ? x + 1 : -2;
    }

    public static int HashBlock(int x)
    {
        Schedule.Block? value = new Schedule.Block { A = 1, B = 2, C = x, D = (long)x << 21 };
        return value.GetHashCode() == value.GetHashCode() ? x - 1 : -2;
    }

    public static int HashGeneric(int x)
    {
        Schedule.Tick? value = new Schedule.Tick { Count = x };
        return Hash(value) == Hash(value) ? x + 1 : -6;
    }
}
