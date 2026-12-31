using System;
using System.Runtime.CompilerServices;

namespace Shipping;

public static class Ledger
{
    // Split a signed adjustment into full seven-unit cartons and a loose remainder.
    // Nonnegative remainders make -1 unit observable as (-1, 6), not (0, -1).
    private static void Split(out int cartons, out int loose, int units)
    {
#if REWRITE
        SplitReversed(out loose, units, out cartons, 7);
#else
        cartons = units / 7;
        loose = units % 7;
        if (loose < 0)
        {
            cartons--;
            loose += 7;
        }
#endif
    }

    private static void SplitReversed(out int loose, int units, out int cartons, int capacity)
    {
        int remainder = units % capacity;
        if (remainder < 0)
        {
            loose = remainder + capacity;
            cartons = units / capacity - 1;
            return;
        }
        cartons = units / capacity;
        loose = remainder;
    }

    private static void Join(int units, out int cartons, out int loose)
    {
        int quotient = units / 7;
        if (units % 7 < 0)
            quotient--;
        loose = units - quotient * 7;
        cartons = quotient;
    }

    private static void Redirect(out int loose, int units, out int cartons)
    {
        Split(out cartons, out loose, units);
    }

    private static void Pass(int units, out int cartons, out int loose, int extra)
    {
        Redirect(out loose, units + extra, out cartons);
    }

    private static void Store<T>(out T destination, T value)
    {
        destination = value;
    }

    private static void Pair<T>(out T right, T first, out T left, T second)
    {
        Store(out left, first);
        Store(out right, second);
    }

    private static void Put(out int destination, int value)
    {
#if REWRITE
        PutAfter(value, out destination);
#else
        destination = value;
#endif
    }

    private static void PutAfter(int value, out int destination)
    {
        destination = value;
    }

    public static int Initialized(int units)
    {
        Split(out int cartons, out int loose, units);
        return cartons * 100 + loose;
    }

    [SkipLocalsInit]
    public static int Seeded(int units)
    {
        int cartons = 17, loose = 19;
        Split(out cartons, out loose, units);
        return cartons * 100 + loose;
    }

    [SkipLocalsInit]
    public static int First(int units)
    {
        Put(out int result, units);
        return result;
    }

    [SkipLocalsInit]
    public static int Last(int units)
    {
        PutAfter(units, out int result);
        return result;
    }

    [SkipLocalsInit]
    public static int Direct(int units)
    {
        Split(out int cartons, out int loose, units);
        return cartons * 100 + loose;
    }

    [SkipLocalsInit]
    public static int Reversed(int units)
    {
        SplitReversed(out int loose, units, out int cartons, 7);
        return cartons * 100 + loose;
    }

    [SkipLocalsInit]
    public static int Joined(int units)
    {
        Join(units, out int cartons, out int loose);
        return cartons * 100 + loose;
    }

    [SkipLocalsInit]
    public static int Wrapped(int units)
    {
        Pass(units, out int cartons, out int loose, 0);
        return cartons * 100 + loose;
    }

    [SkipLocalsInit]
    public static int Generic(int units)
    {
        int quotient = units / 7 - (units % 7 < 0 ? 1 : 0);
        Pair(out int loose, quotient, out int cartons, units - quotient * 7);
        return cartons * 100 + loose;
    }

    [SkipLocalsInit]
    public static int Alias(int units)
    {
        Join(units, out int shared, out shared);
        return shared;
    }

    // Only the order of writes differs when the storage is shared.
    [SkipLocalsInit]
    public static int AliasReversed(int units)
    {
        int q = units / 7 - (units % 7 < 0 ? 1 : 0);
        Pair(out int shared, q, out shared, units - q * 7);
        return shared;
    }

    private static void Commit(out int cartons, int step, out int loose)
    {
        if (step < 0)
            throw null;
        cartons = 3;
        if (step == 0)
            throw null;
        loose = 5;
        if (step == 1)
            throw null;
    }

    public static int Interrupted(int step)
    {
        int cartons = 17, loose = 19;
        try
        {
            Commit(out cartons, step, out loose);
            return cartons * 100 + loose;
        }
        catch (NullReferenceException)
        {
            return 10000 + cartons * 100 + loose;
        }
    }

    private static void CommitAndClose(out int cartons, int step, out int loose)
    {
        try
        {
            Commit(out cartons, step, out loose);
        }
        finally
        {
            loose = 11;
        }
    }

    public static int Cleanup(int step)
    {
        int cartons = 17, loose = 19;
        try
        {
            CommitAndClose(out cartons, step, out loose);
            return cartons * 100 + loose;
        }
        catch (NullReferenceException)
        {
            return 10000 + cartons * 100 + loose;
        }
    }

    public static int Filter(int step)
    {
        int cartons = 17, loose = 19, before = 0;
        try
        {
            CommitAndClose(out cartons, step, out loose);
            return cartons * 100 + loose;
        }
        catch (NullReferenceException) when ((before = loose) > 0)
        {
            return before * 10000 + cartons * 100 + loose;
        }
    }
}
