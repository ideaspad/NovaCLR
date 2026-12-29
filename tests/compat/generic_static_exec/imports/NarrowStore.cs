namespace Shared;

public static class Cell<T>
{
    public static T Value;
    public static readonly T Frozen;
    [System.ThreadStatic] public static T Local;
}

public static class ThreadCell<T>
{
    [System.ThreadStatic] public static T Local;
    public static readonly T Initial;

    private static T ReadBack() => Local;

    static ThreadCell()
    {
        ++Home.ThreadRuns;
        Local = Cell<T>.Value;
        Initial = ReadBack();
    }
}

public static class ThreadFailure<T>
{
    [System.ThreadStatic] public static T Local;

    static ThreadFailure()
    {
        ++Home.ThreadFaults;
        Local = Cell<T>.Value;
        Home.ThreadQuotient = 84 / Home.ThreadDivisor;
    }
}

public static class Initialized<T>
{
    public static T Value;
    public static readonly T Initial;
    private static T ReadBack() => Value;

    static Initialized()
    {
        int ticket = ++Home.Count;
        Value = Cell<T>.Value;
        Initial = ReadBack();
        Home.Trace = Home.Trace * 10 + ticket;
        Home.Quotient = 84 / Home.Divisor;
    }
}

public static class Home
{
    internal static int Count, Trace, Divisor, Quotient;
    internal static int ThreadRuns, ThreadFaults, ThreadDivisor, ThreadQuotient;

    public static int ReadThread(int x) => Cell<sbyte>.Local;
    public static int LocalSlots(int x) => ThreadCell<sbyte>.Local * 1000 + ThreadCell<byte>.Local;
    public static int LocalWords(int x) => ThreadCell<short>.Local * 10000 + ThreadCell<ushort>.Local;
    public static int Runs(int x) => ThreadRuns;

    public static int SignedHigh(int x) => (int)(Cell<long>.Value >> 32);
    public static int UnsignedHigh(int x) => (int)(Cell<ulong>.Value >> 32);
    public static int LocalBits(int x) =>
        System.BitConverter.ToInt32(System.BitConverter.GetBytes(ThreadCell<float>.Local), 0);

    public static int CheckEdits(int x) =>
        Cell<int>.Value == int.MinValue + x && Cell<uint>.Value == int.MaxValue &&
        SignedHigh(0) == 0x11223344 + x && UnsignedHigh(0) == unchecked((int)0xfedcba98) + x &&
        Cell<float>.Value == x && Cell<double>.Value == x ? 1 : 0;


    public static int Adjust(int x)
    {
        ThreadDivisor = x;
        return ThreadFaults * 100 + ThreadQuotient;
    }


    public static int Configure(int x)
    {
        Divisor = x;
        return Count * 100000 + Trace * 100 + Quotient;
    }

    public static int LocalByte(int x) => Initialized<sbyte>.Value;
    public static int LocalWord(int x) => Initialized<short>.Value;

    public static int LocalFault(int x)
    {
        try { return Initialized<ushort>.Value; }
        catch (System.TypeInitializationException error)
        {
            return error.InnerException is System.DivideByZeroException ? -Count : -1;
        }
    }

    public static int SeedBytes(int x)
    {
        Cell<sbyte>.Value = (sbyte)x;
        Cell<byte>.Value = (byte)x;
        return ReadBytes(0);
    }

    public static int ReadBytes(int x) => Cell<sbyte>.Value * 1000 + Cell<byte>.Value;

    public static int SeedWords(int x)
    {
        Cell<short>.Value = (short)x;
        Cell<ushort>.Value = (ushort)x;
        return ReadWords(0);
    }

    public static int ReadWords(int x) => Cell<short>.Value * 10000 + Cell<ushort>.Value;
}
