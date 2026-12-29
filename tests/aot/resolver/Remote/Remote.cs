#if WIDE_MIDDLE
extern alias tail;
using Leaf = tail::Remote;
#endif
public static class Remote
{
    public static int Bump(int value) => unchecked(value + 13);
    public static int Combine(int x, int y) => unchecked(x + y);
    public static long Multiply(long x, long y) => checked(x * y);
    public static ulong Multiply(ulong x, ulong y) => checked(x * y);
    public static long Divide(long value, int divisor) => value / divisor;
#if WIDE_TWIN
    public static long Seed() => 0x377302ab562bc729L;
#else
    public static long Seed() => unchecked((long)0xad99ca082163fe67UL);
#endif

    private static long Shift(long bits, int count)
    {
        bits = unchecked((bits << count) ^ (bits >> 17));
        return unchecked(bits + (bits >> 33));
    }

    public static int Fold(int shift, long bits, int count, ulong salt)
    {
        long result = Shift(bits ^ (long)salt, shift);
        for (int i = 0; i < (count & 3); ++i)
            result = unchecked((result << 11) ^ (result >> 31) ^ bits);
        return (int)(result ^ (result >> 32));
    }

    public static long Reduce(long bits, int divisor) => Divide(Shift(bits, divisor), divisor);

#if WIDE_MIDDLE
    public static long Through(long bits, int y) => Leaf.Divide(bits, y);
    public static long Layer(long bits, int y) => Divide(Through(bits, y), y - 1);
    public static long Salted(long bits, int y) => Leaf.Reduce(bits ^ Leaf.Seed(), y);
    public static ulong Scale(ulong bits, int y) => Leaf.Multiply(bits, (uint)y);
    public static long Pick(long bits, int y) => y < 0 ? Leaf.Seed() ^ bits : Through(bits, y) ^ Seed();
    public static long Blocked(long bits) => tail::Initialized.Echo(bits);
    public static long Constructed(long bits) => tail::Generic<int>.Echo(bits);

    public static void ChainTokens()
    {
        const System.Reflection.BindingFlags flags = System.Reflection.BindingFlags.Static |
            System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.NonPublic;
        foreach (System.Type type in new[] {typeof(Remote), typeof(Leaf)})
        foreach (var method in type.GetMethods(flags))
        {
            string name = method.Name == "Multiply" && method.ReturnType == typeof(ulong)
                ? "Unsigned" : method.Name;
            System.Console.WriteLine($"{type.Assembly.GetName().Name} {method.MetadataToken:X8} {name}");
        }
    }
#endif
}

public static class Initialized
{
    static Initialized() { }
    public static long Echo(long value) => value;
}

public static class Generic<T>
{
    public static long Echo(long value) => value;
}
