using System;
using System.Collections.Generic;

public enum Tiny : sbyte { Low = -128, High = 127 }
public enum Octet : byte { Low = 0, High = 255 }
public enum Small : short { Low = -32768, High = 32767 }
public enum HalfWord : ushort { Low = 0, High = 65535 }
public enum Plain : int { Low = int.MinValue, High = int.MaxValue }
public enum Word : uint { Low = 0, High = uint.MaxValue }
public enum Other : uint { Low = 0, High = uint.MaxValue }
public enum Wide : long { Low = long.MinValue, High = long.MaxValue }
public enum Unsigned : ulong { Low = 0, High = ulong.MaxValue }

public static class Entry
{
    public static int I1(int x) => Comparer<sbyte>.Default.Compare((sbyte)(x >> 24), (sbyte)~(x >> 24));
    public static int U1(int x) => Comparer<byte>.Default.Compare((byte)x, (byte)(x >> 24));
    public static int I2(int x) => Comparer<short>.Default.Compare((short)(x >> 16), (short)~(x >> 16));
    public static int U2(int x) => Comparer<ushort>.Default.Compare((ushort)x, (ushort)(x >> 16));
    public static int I4(int x) => Comparer<int>.Default.Compare(x, x >> 1);
    public static int U4(int x) => Comparer<uint>.Default.Compare((uint)x, 0x80000000U);
    public static int I8(int x) => Comparer<long>.Default.Compare((long)x << 32, x);
    public static int U8(int x) => Comparer<ulong>.Default.Compare((ulong)(uint)x << 32, 0x8000000000000000UL);
    public static int E1(int x) => Comparer<Tiny>.Default.Compare((Tiny)(x >> 24), (Tiny)~(x >> 24));
    public static int E2(int x) => Comparer<Octet>.Default.Compare((Octet)x, (Octet)(x >> 24));
    public static int E3(int x) => Comparer<Small>.Default.Compare((Small)(x >> 16), (Small)~(x >> 16));
    public static int E4(int x) => Comparer<HalfWord>.Default.Compare((HalfWord)x, (HalfWord)(x >> 16));
    public static int E5(int x) => Comparer<Plain>.Default.Compare((Plain)x, (Plain)(x >> 1));
    public static int E6(int x) => Comparer<Word>.Default.Compare((Word)x, (Word)0x80000000U);
    public static int E7(int x) => Comparer<Wide>.Default.Compare((Wide)((long)x << 32), (Wide)x);
    public static int E8(int x) =>
        Comparer<Unsigned>.Default.Compare((Unsigned)((ulong)(uint)x << 32), (Unsigned)0x8000000000000000UL);
    public static int Another(int x) => Comparer<Other>.Default.Compare((Other)x, (Other)0x80000000U);

    public static int Distinct(int x)
    {
        var word = Comparer<Word>.Default;
        var other = Comparer<Other>.Default;
        var value = Comparer<uint>.Default;
        GC.Collect();
        return ReferenceEquals(word, Comparer<Word>.Default)
            && ReferenceEquals(value, Comparer<uint>.Default)
            && !ReferenceEquals(word, other)
            && !ReferenceEquals(value, word)
            && !ReferenceEquals(value, Comparer<int>.Default)
            && !ReferenceEquals(word, EqualityComparer<Word>.Default)
            ? word.Compare((Word)x, Word.Low) ^ other.Compare((Other)x, Other.High) ^ value.Compare((uint)x, 9)
            : ~x;
    }

    public static int Unsupported(int x) => Comparer<bool>.Default.Compare(x == 0, x < 0);

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [I1, U1, I2, U2, I4, U4, I8, U8, E1, E2, E3, E4, E5, E6,
            E7, E8, Another, Distinct, Unsupported];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
