using System;
using System.Runtime.CompilerServices;

public static class NativeDirection
{
    private readonly struct Snapshot
    {
        public readonly nint N;
        public readonly nuint U;
        public readonly long L;
        public readonly ulong UL;
        public readonly int I;

        public Snapshot(int x)
        {
            N = x;
            U = (uint)x;
            L = x;
            UL = (uint)x;
            I = x;
        }
    }

    public static int ReadonlyFields(int x)
    {
        var s = new Snapshot(x);
        return Read(in s.N) + 3 * Read(in s.U) + 5 * Read(in s.L) + 7 * Read(in s.UL) + 11 * Read(in s.I);
    }

    private static int Read(in nint v) => (int)(v ^ (v >> 17));
    private static int Read(in nuint v) => (int)(v ^ (v >> 17));
    private static int Read(in long v) => (int)(v ^ (v >> 17));
    private static int Read(in ulong v) => (int)(v ^ (v >> 17));
    private static int Read(in int v) => v ^ (v >> 17);

    private static void Seed(out nint v, int x) => v = unchecked((nint)0x1234567800000000L) ^ x;
    private static void Seed(out nuint v, int x) => v = unchecked((nuint)0xFEDCBA9800000000UL) ^ (uint)x;
    private static void Seed(out long v, int x) => v = 0x1234567800000000L ^ x;
    private static void Seed(out ulong v, int x) => v = 0xFEDCBA9800000000UL ^ (uint)x;
    private static void Seed(out int v, int x) => v = x;

    private static void Change(ref nint v) => v += 17;
    private static void Change(ref nuint v) => v += 17;
    private static void Change(ref long v) => v += 17;
    private static void Change(ref ulong v) => v += 17;
    private static void Change(ref int v) => v += 17;

    private static void Copy(in nint v, out nint saved) => saved = v;
    private static void Copy(in nuint v, out nuint saved) => saved = v;
    private static void Copy(in long v, out long saved) => saved = v;
    private static void Copy(in ulong v, out ulong saved) => saved = v;
    private static void Copy(in int v, out int saved) => saved = v;

    // A write through a different alias must remain visible to the in parameter.
    private static void Relay(in nint source, out nint saved, ref nint slot)
    {
        Change(ref slot);
        Copy(in source, out saved);
    }

    private static void Relay(in nuint source, out nuint saved, ref nuint slot)
    {
        Change(ref slot);
        Copy(in source, out saved);
    }

    private static void Relay(in long source, out long saved, ref long slot)
    {
        Change(ref slot);
        Copy(in source, out saved);
    }

    private static void Relay(in ulong source, out ulong saved, ref ulong slot)
    {
        Change(ref slot);
        Copy(in source, out saved);
    }

    private static void Relay(in int source, out int saved, ref int slot)
    {
        Change(ref slot);
        Copy(in source, out saved);
    }

    [SkipLocalsInit]
    public static int Native(int x)
    {
        Seed(out nint v, x);
        Relay(in v, out nint saved, ref v);
        return Read(in saved) + 3 * Read(in v);
    }

    [SkipLocalsInit]
    public static int Unsigned(int x)
    {
        Seed(out nuint v, x);
        Relay(in v, out nuint saved, ref v);
        return Read(in saved) + 3 * Read(in v);
    }

    [SkipLocalsInit]
    public static int Int64(int x)
    {
        Seed(out long v, x);
        Relay(in v, out long saved, ref v);
        return Read(in saved) + 3 * Read(in v);
    }

    [SkipLocalsInit]
    public static int UInt64(int x)
    {
        Seed(out ulong v, x);
        Relay(in v, out ulong saved, ref v);
        return Read(in saved) + 3 * Read(in v);
    }

    [SkipLocalsInit]
    public static int Int32(int x)
    {
        Seed(out int v, x);
        Relay(in v, out int saved, ref v);
        return Read(in saved) + 3 * Read(in v);
    }

    private static void Pair(out nint first, out nint second, int x)
    {
        first = x + 1;
        second = first * 3 + 7;
    }

    [SkipLocalsInit]
    public static int Alias(int x)
    {
        nint value;
        Pair(out value, out value, x);
        return (int)value;
    }

    private static void Either(out nint value, int x)
    {
        if (x < 0)
        {
            value = ~x;
            return;
        }
        value = x + 9;
    }

    [SkipLocalsInit]
    public static int Branch(int x)
    {
        Either(out nint value, x);
        return (int)value;
    }

    private static int Checked(out nint value, int x)
    {
        value = x ^ 37;
        return checked(x + 1);
    }

    [SkipLocalsInit]
    public static int CatchWritten(int x)
    {
        nint value = ~x;
        try
        {
            return Checked(out value, x) + (int)value;
        }
        catch (OverflowException)
        {
            return (int)value;
        }
    }

    [SkipLocalsInit]
    public static int CatchUnassigned(int x)
    {
        try
        {
            return Checked(out nint value, x) + (int)value;
        }
        catch (OverflowException)
        {
            return ~x;
        }
    }
}
