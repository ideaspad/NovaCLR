using System;
using System.Collections.Generic;

public enum Tiny : sbyte { Low = -128, High = 127 }
public enum Word : uint { Low = 0, High = uint.MaxValue }
public enum Other : uint { Low = 0, High = uint.MaxValue }
public enum Wide : long { Low = long.MinValue, High = long.MaxValue }

public static class Entry
{
    public static int SignedByte(int x)
    {
        IComparer<sbyte> order = Comparer<sbyte>.Default;
        return order.Compare((sbyte)(x >> 24), (sbyte)~(x >> 24));
    }

    public static int ByteOrder(int x)
    {
        IComparer<byte> order = Comparer<byte>.Default;
        return order.Compare((byte)x, (byte)(x >> 24));
    }

    public static int SignedShort(int x)
    {
        IComparer<short> order = Comparer<short>.Default;
        return order.Compare((short)(x >> 16), (short)~(x >> 16));
    }

    public static int HalfWordOrder(int x)
    {
        IComparer<ushort> order = Comparer<ushort>.Default;
        return order.Compare((ushort)x, (ushort)(x >> 16));
    }

    public static int WordOrder(int x)
    {
        IComparer<uint> order = Comparer<uint>.Default;
        return order.Compare((uint)x, 0x80000000U);
    }

    public static int WideOrder(int x)
    {
        IComparer<long> order = Comparer<long>.Default;
        return order.Compare((long)x << 32, x);
    }

    public static int UnsignedOrder(int x)
    {
        IComparer<ulong> order = Comparer<ulong>.Default;
        return order.Compare((ulong)(uint)x << 32, 0x8000000000000000UL);
    }

    public static int EnumWord(int x)
    {
        IComparer<Word> order = Comparer<Word>.Default;
        return order.Compare((Word)x, (Word)0x80000000U);
    }

    public static int EnumOther(int x)
    {
        IComparer<Other> order = Comparer<Other>.Default;
        return order.Compare((Other)x, (Other)0x80000000U);
    }

    public static int EnumTiny(int x)
    {
        IComparer<Tiny> order = Comparer<Tiny>.Default;
        return order.Compare((Tiny)(x >> 24), (Tiny)~(x >> 24));
    }

    public static int EnumLong(int x)
    {
        IComparer<Wide> order = Comparer<Wide>.Default;
        return order.Compare((Wide)((long)x << 32), (Wide)x);
    }

    public static int Retained(int x)
    {
        IComparer<Word> first = Comparer<Word>.Default;
        IComparer<Other> second = Comparer<Other>.Default;
        IComparer<uint> number = Comparer<uint>.Default;
        GC.Collect();
        return ReferenceEquals(first, Comparer<Word>.Default)
            && ReferenceEquals(number, Comparer<uint>.Default)
            && !ReferenceEquals(first, second)
            && !ReferenceEquals(first, number)
            ? first.Compare((Word)x, Word.Low) ^ second.Compare((Other)x, Other.High) ^ number.Compare((uint)x, 9)
            : ~x;
    }

    private static IComparer<Word> Forward(IComparer<Word> value)
    {
        GC.Collect();
        return value;
    }

    private static int CallWord(IComparer<Word> value, int x) => value.Compare((Word)x, (Word)7);

    public static int ThroughMethod(int x) => CallWord(Forward(Comparer<Word>.Default), x);

    private static int CallLong(IComparer<long> value, int x) => value.Compare((long)x << 32, x);

    public static int ThroughLong(int x) => CallLong(Comparer<long>.Default, x);

    public static int NullReceiver(int x)
    {
        try
        {
            return CallWord(null, x);
        }
        catch (NullReferenceException)
        {
            return CallWord(Comparer<Word>.Default, x) ^ 0x3322;
        }
    }

    public static int Alternate(int x)
    {
        IComparer<Word> order = x < 0 ? new ReverseOrder() : Comparer<Word>.Default;
        GC.Collect();
        return CallWord(order, x);
    }

    public static int Explicit(int x)
    {
        // Discover the slot before constructing the local instances. Their
        // per-object state must remain live across subsequent collections.
        int first = CallLong(Comparer<long>.Default, x);
        IComparer<long> a = new Stateful(x);
        IComparer<long> b = new Stateful(x + 13);
        GC.Collect();
        return first ^ CallLong(a, x) ^ (CallLong(b, ~x) * 31);
    }

    public static int LocalOnly(int x) => CallWord(Forward(new ReverseOrder()), x);

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [SignedByte, ByteOrder, SignedShort, HalfWordOrder, WordOrder,
            WideOrder, UnsignedOrder, EnumWord, EnumOther, EnumTiny, EnumLong, Retained, ThroughMethod,
            ThroughLong, NullReceiver, Alternate, Explicit, LocalOnly];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}

public sealed class ReverseOrder : IComparer<Word>
{
    public int Compare(Word left, Word right)
    {
        GC.Collect();
        return left == right ? 0 : left < right ? 7 : -11;
    }
}

public sealed class Stateful : IComparer<long>
{
    private readonly int seed;

    public Stateful(int value) { seed = value; }

    public int Compare(long left, long right) => 123456;

    int IComparer<long>.Compare(long left, long right)
    {
        GC.Collect();
        return seed ^ (left < right ? 17 : -23);
    }
}
