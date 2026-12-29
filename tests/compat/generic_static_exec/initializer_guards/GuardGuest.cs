using System;
using Shared;

// The outer guard belongs to the guest. Its first initializer failure
// comes from the independently cached guard in the defining assembly.
static class Bridge<T>
{
    public static readonly int Value;
    static Bridge()
    {
        ++Ledger.BridgeStarts;
        Value = Failed.Value;
    }
}

public static class Guest
{
    public static int Seed(int x) => Ledger.Seed = x;
    public static int Starts(int x) => Ledger.Starts;
    public static int Read(int x) => Primary.Value;
    public static int Initial(int x) => Primary.Initial;
    public static int Closed(int x) => Band<int>.Seen;
    public static int Next(int x) => Band<string>.Seen;
    public static int Edit(int x)
    {
        ref int value = ref Primary.Value;
        value += x;
        return value;
    }

    public static int Wide(int x)
    {
        ref long value = ref Primary.Wide;
        value += (long)x << 32;
        return (int)(value >> 32);
    }

    public static int Local(int x) => Primary.Local += x;
    public static int Writes(int x) => WriteFirst.Number = x;
    static int Add(ref int value, int x) => value += x;
    public static int ByAddress(int x) => Add(ref WriteFirst.Number, x);
    public static int LazyCount(int x) => Ledger.LazyStarts;
    public static int LazyTicket(int x) => Shared.Lazy.Ticket;
    public static int Divisor(int x) => Ledger.Divisor = x;
    public static int Uncaught(int x) => Failed.Value;
    public static int Crossing(int x)
    {
        try { return Bridge<int>.Value; }
        catch (TypeInitializationException error)
        {
            return error.InnerException is TypeInitializationException inner &&
                inner.InnerException is DivideByZeroException ? -Ledger.BridgeStarts : -10;
        }
    }

    public static int Failure(int x)
    {
        try { return Failed.Value; }
        catch (TypeInitializationException error)
        {
            return error.InnerException is DivideByZeroException ? -Ledger.Faults : -9;
        }
    }

    public static int Nested(int x)
    {
        try { return Outer<byte>.Value; }
        catch (TypeInitializationException error)
        {
            return error.InnerException is TypeInitializationException ? -Ledger.Nested : -7;
        }
    }

    public static int Sibling(int x)
    {
        try { return Outer<int>.Value; }
        catch (TypeInitializationException error)
        {
            return error.InnerException is TypeInitializationException ? -Ledger.Nested : -6;
        }
    }

    public static int Repeated(int x)
    {
        try { return Failed.Value; }
        catch (TypeInitializationException first)
        {
            try { return Failed.Value; }
            catch (TypeInitializationException second)
            {
                return ReferenceEquals(first, second) ? -Ledger.Faults : -5;
            }
        }
    }
}
