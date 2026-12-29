using System;
using System.Collections.Generic;

public enum Tiny : sbyte { Minus = -1, Zero = 0 }
public enum Octet : byte { Zero, Max = 255 }
public enum Signed : short { Min = short.MinValue, Zero = 0 }
public enum HalfWord : ushort { Zero, Max = ushort.MaxValue }
public enum Plain : int { Zero, Minus = -1 }
public enum Word : uint { Zero, High = 0x80000000 }
public enum Another : uint { Zero, High = 0x80000000 }
public enum Wide : long { Zero, Min = long.MinValue }
public enum Unsigned : ulong { Zero, Max = ulong.MaxValue }

public static class Entry
{
    public static int TinyEqual(int x) => EqualityComparer<Tiny>.Default.Equals((Tiny)x, (Tiny)(x >> 8)) ? 5 : -3;
    public static int TinyHash(int x) => EqualityComparer<Tiny>.Default.GetHashCode((Tiny)(x >> 24));
    public static int OctetEqual(int x) => EqualityComparer<Octet>.Default.Equals((Octet)x, (Octet)(x >> 8)) ? 5 : -3;
    public static int OctetHash(int x) => EqualityComparer<Octet>.Default.GetHashCode((Octet)(x >> 24));
    public static int ShortEqual(int x) => EqualityComparer<Signed>.Default.Equals((Signed)x, (Signed)(x >> 16)) ? 5 : -3;
    public static int ShortHash(int x) => EqualityComparer<Signed>.Default.GetHashCode((Signed)(x >> 16));
    public static int UShortEqual(int x) =>
        EqualityComparer<HalfWord>.Default.Equals((HalfWord)x, (HalfWord)(x >> 16)) ? 5 : -3;
    public static int UShortHash(int x) => EqualityComparer<HalfWord>.Default.GetHashCode((HalfWord)(x >> 16));
    public static int IntEqual(int x) => EqualityComparer<Plain>.Default.Equals((Plain)x, Plain.Minus) ? 5 : -3;
    public static int IntHash(int x) => EqualityComparer<Plain>.Default.GetHashCode((Plain)x);
    public static int UIntEqual(int x) => EqualityComparer<Word>.Default.Equals((Word)x, Word.High) ? 5 : -3;
    public static int UIntHash(int x) => EqualityComparer<Word>.Default.GetHashCode((Word)x);
    public static int LongEqual(int x) =>
        EqualityComparer<Wide>.Default.Equals((Wide)((long)x << 32), Wide.Min) ? 5 : -3;
    public static int LongHash(int x) => EqualityComparer<Wide>.Default.GetHashCode((Wide)(((long)x << 32) | 45L));
    public static int ULongEqual(int x) =>
        EqualityComparer<Unsigned>.Default.Equals((Unsigned)((ulong)(uint)x << 32), (Unsigned)0) ? 5 : -3;
    public static int ULongHash(int x) =>
        EqualityComparer<Unsigned>.Default.GetHashCode((Unsigned)(((ulong)(uint)x << 32) | 11UL));
    public static int AnotherHash(int x) => EqualityComparer<Another>.Default.GetHashCode((Another)x);

    public static int Identity(int x)
    {
        var word = EqualityComparer<Word>.Default;
        var other = EqualityComparer<Another>.Default;
        GC.Collect();
        return ReferenceEquals(word, EqualityComparer<Word>.Default) &&
               ReferenceEquals(other, EqualityComparer<Another>.Default) &&
               !ReferenceEquals(word, other) && !ReferenceEquals(word, EqualityComparer<Plain>.Default) &&
               !ReferenceEquals(other, EqualityComparer<Unsigned>.Default)
            ? word.GetHashCode((Word)x) : ~x;
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [TinyEqual, TinyHash, OctetEqual, OctetHash, ShortEqual, ShortHash,
            UShortEqual, UShortHash, IntEqual, IntHash, UIntEqual, UIntHash, LongEqual, LongHash,
            ULongEqual, ULongHash, AnotherHash, Identity];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
