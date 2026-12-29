using System;

namespace Shared;

public static class Ledger
{
    public static int Seed, Starts, Faults, Divisor, Nested, FirstWriter, LazyStarts, BridgeStarts;
}

// A successful cycle. Each Band<T> observes the in-progress value or the
// most recent assignment, depending on when its own initializer first ran.
public sealed class Primary
{
    public static int Value;
    public static readonly int Initial;
    public static long Wide;
    [ThreadStatic] public static int Local;

    static Primary()
    {
        ++Ledger.Starts;
        Value = Ledger.Seed;
        Initial = Band<int>.Seen;
        Wide = (long)Value << 32;
        Local = Value + 8;
        Value += 17;
    }
}

public static class Band<T>
{
    public static readonly int Seen;
    static Band()
    {
        int ticket = ++Ledger.Starts;
        Seen = Primary.Value * 10 + ticket;
    }
}

public static class WriteFirst
{
    public static int Number;
    static WriteFirst()
    {
        ++Ledger.FirstWriter;
        Number = 5;
    }
}

public static class Lazy
{
    public static readonly int Ticket = ++Ledger.LazyStarts;
}

public static class Failed
{
    public static int Value;
    static Failed()
    {
        ++Ledger.Faults;
        Value = 84 / Ledger.Divisor;
    }
}

public static class Outer<T>
{
    public static int Value;
    static Outer()
    {
        ++Ledger.Nested;
        Value = Failed.Value;
    }
}

public static class LocalAccess
{
    public static int Configure(int x)
    {
        Ledger.Seed = x;
        return Ledger.Starts;
    }

    public static int Initial(int x) => Primary.Initial;
    public static int Read(int x) => Primary.Value;
    public static int Edit(int x) => Primary.Value += x;
    public static int Wide(int x) => (int)(Primary.Wide >> 32);
    public static int Thread(int x) => Primary.Local;
    public static int Closed(int x) => Band<string>.Seen;
    public static int Writes(int x) => WriteFirst.Number + 100 * Ledger.FirstWriter;
    public static int Attempts(int x) => Ledger.Faults * 10 + Ledger.Nested;
    public static int Failure(int x)
    {
        try { return Failed.Value; }
        catch (TypeInitializationException error)
        {
            return error.InnerException is DivideByZeroException ? -Ledger.Faults : -8;
        }
    }
}
