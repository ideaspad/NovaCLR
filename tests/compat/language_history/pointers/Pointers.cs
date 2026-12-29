public static unsafe partial class Language14
{
    private static int Increment(int x) => x + 1;
    private static int Read(in int x) => x + 11;
    private static int Multiply(in int x) => x * 5;
    private static int Assign(out int x) => x = 260;
    private static int Borrow(ref readonly int x) => x * 3;
    private static int Change(ref int x) => ++x;
    private static ref int Alias(ref int x) => ref x;
    private static ref readonly int View(in int x) => ref x;
    private static int Step(byte x, short y, char z) => x * z + y;
    private static ushort Mix(uint x, sbyte y) => (ushort)(x + y);
    private static int First(byte[] x) => x[0];
    private static int Apply(delegate* managed<int, int> f, int x) => f(x + 45);
    private static delegate* managed<int, int> Select() => &Increment;

    public static int Control()
    {
        delegate* managed<int, int> f = &Increment;
        return f(41);
    }

    public static int Readonly()
    {
        delegate* managed<in int, int> f = &Read;
        int x = 45;
        return f(in x);
    }

    public static int Write()
    {
        delegate* managed<out int, int> f = &Assign;
        return f(out int x) + x;
    }

    public static int Location()
    {
        delegate* managed<ref readonly int, int> f = &Borrow;
        int x = 12;
        return f(in x);
    }

    public static int Update()
    {
        delegate* managed<ref int, int> f = &Change;
        int x = 1;
        return f(ref x) + x;
    }

    public static int Aliased()
    {
        delegate* managed<ref int, ref int> f = &Alias;
        int x = 43;
        f(ref x) = 271;
        return x;
    }

    public static int Viewed()
    {
        delegate* managed<in int, ref readonly int> f = &View;
        int x = 13;
        return f(in x);
    }

    public static int Narrow()
    {
        delegate* managed<byte, short, char, int> f = &Step;
        return f(255, -125, 'a');
    }

    public static int Unsigned()
    {
        delegate* managed<uint, sbyte, ushort> f = &Mix;
        return f(65539, -7);
    }

    public static int Vector()
    {
        delegate* managed<byte[], int> f = &First;
        return f(new byte[] { 17 });
    }

    public static int Relay() => Apply(&Increment, -1);
    public static int Factory() => Select()(32);

    private static int ReadThrough(in int x)
    {
        delegate* managed<in int, int> f = &Read;
        return f(in x);
    }

    public static int PassReadonly()
    {
        int x = 23;
        return ReadThrough(in x);
    }

    private static int AssignThrough(out int x)
    {
        delegate* managed<out int, int> f = &Assign;
        return f(out x) - x;
    }

    public static int PassOutput() => AssignThrough(out int x) + x;

    private static int Invoke(delegate* managed<in int, int> f, in int x) => f(in x);

    private static delegate* managed<in int, int> Choose(bool flag)
        => flag ? &Read : &Multiply;

    public static int ChooseBoth()
    {
        int x = 7;
        return Invoke(Choose(false), in x) - Invoke(Choose(true), in x);
    }

    private static int Merged(bool flag, int x)
    {
        delegate* managed<in int, int> f = flag ? &Multiply : &Read;
        return f(in x);
    }

    public static int MergeBoth() => Merged(true, -4) + Merged(false, 9);

    private static bool Toggle(ref bool x) => x = !x;
    public static int Boolean()
    {
        bool x = true;
        delegate* managed<ref bool, bool> f = &Toggle;
        return (f(ref x) ? 8 : 2) + (x ? 3 : 4);
    }

    private static long Large(in long x) => x * 7;
    public static int WideRead()
    {
        long x = (1L << 40) + 29;
        delegate* managed<in long, long> f = &Large;
        return (int)f(in x);
    }

    private static void Store(out ulong x) => x = (1UL << 63) + 3;
    public static int WideWrite()
    {
        delegate* managed<out ulong, void> f = &Store;
        f(out ulong x);
        return (int)(x >> 61) + (int)x;
    }

    private static long Double(long x) => x * 2;
    public static int Signed()
    {
        delegate* managed<long, long> f = &Double;
        return (int)f(-128);
    }

    private static ulong Reduce(ulong x) => x / 2;
    public static int UnsignedWide()
    {
        delegate* managed<ulong, ulong> f = &Reduce;
        return (int)(f(1UL << 63) >> 58);
    }

    private static nint AddNative(in nint x) => x + 27;
    private static void AssignNative(out nuint x) => x = 83;

    public static int NativeRead()
    {
        nint x = -32;
        delegate* managed<in nint, nint> f = &AddNative;
        return (int)f(in x);
    }

    public static int NativeWrite()
    {
        delegate* managed<out nuint, void> f = &AssignNative;
        f(out nuint x);
        return (int)x;
    }

    private static int Divide(in int x, byte y) => x / y;
    public static int Recover()
    {
        int x = 152;
        delegate* managed<in int, byte, int> f = &Divide;
        try
        {
            return f(in x, 0);
        }
        catch (System.DivideByZeroException)
        {
            return f(in x, 8);
        }
    }

    private static int Both(ref int x, in int y, out int z, ref readonly int w)
    {
        z = x + y;
        x += w;
        return x - z;
    }

    public static int Directions()
    {
        int x = 8, y = -2, w = 5;
        delegate* managed<ref int, in int, out int, ref readonly int, int> f = &Both;
        return f(ref x, in y, out int z, in w) + x + z;
    }

    private static int ThroughReturn(in int x)
    {
        delegate* managed<in int, ref readonly int> f = &View;
        delegate* managed<in int, int> g = &Multiply;
        return g(in f(in x));
    }

    public static int ReadReturn()
    {
        int x = -5;
        return ThroughReturn(in x);
    }

    private static ref int Expose(ref int x, ref int other, int step)
    {
        delegate* managed<ref int, ref int> f = &Alias;
        f(ref other) += step;
        return ref f(ref x);
    }

    public static int RefReturn()
    {
        int x = 1, other = 2;
        Expose(ref x, ref other, 7) = 70;
        return x + other;
    }
}
