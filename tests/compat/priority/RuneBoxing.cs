#nullable disable
using System;
using System.Runtime.CompilerServices;
using System.Text;

public static class RuneBoxingCases
{
    private static int Scalar(int x) =>
        x == 0 ? 0 : x == 1 ? 0xd7ff : x == -1 ? 0xe000 : x < 0 ? 0x1f680 : 0x10ffff;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object Box(int x) => new Rune(Scalar(x));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Test(object value) =>
        value is Rune rune ? rune.Value : -1;

    public static int RoundTrip(int x)
    {
        object boxed = Box(x);
        GC.Collect();
        Rune copy = (Rune)boxed;
        return copy.Value ^ (copy.Utf16SequenceLength << 24);
    }

    public static int ExactType(int x)
    {
        int value = Scalar(x);
        if (Test(value) != -1 || Test((uint)value) != -1 || Test(null) != -1) return -2;
        if (Test((char)value) != -1 || Test("text") != -1) return -3;
        return Test(Box(x));
    }

    public static int BoxedEquality(int x)
    {
        object first = Box(x);
        object second = Box(x);
        if (object.ReferenceEquals(first, second)) return -1;
        if (!object.Equals(first, second) || !first.Equals(second)) return -2;
        if (object.Equals(first, Scalar(x)) || object.Equals(first, 1 + Scalar(x))) return -3;
        if (first.Equals(Box(x == 0 ? 1 : 0))) return -4;
        return ((Rune)second).Value;
    }

    public static int ArrayOwner(int x)
    {
        var entries = new object[] { Box(x), Scalar(x), null };
        entries[2] = entries[0];
        entries[0] = null;
        GC.Collect(0);
        GC.Collect();
        if (entries[1] is Rune || entries[2] is int) return -1;
        return ((Rune)entries[2]).Value ^ 37;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Unbox(object value) => ((Rune)value).Value;

    public static int InvalidCasts(int x)
    {
        int code = 0;
        try { _ = Unbox(Scalar(x)); }
        catch (InvalidCastException) { code |= 1; }
        try { _ = (int)Box(x); }
        catch (InvalidCastException) { code |= 2; }
        try { _ = Unbox("not a scalar"); }
        catch (InvalidCastException) { code |= 4; }
        try { _ = Unbox(null); }
        catch (NullReferenceException) { code |= 8; }
        return x ^ code;
    }
}
