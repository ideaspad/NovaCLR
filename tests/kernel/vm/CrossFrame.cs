using System;

namespace Nova.Tests;

public static class CrossFrame
{
    private static int trace;

    private static int Below(int value)
    {
        try
        {
            trace = 1;
            return checked(value + 1);
        }
        finally
        {
            trace = trace * 10 + 3;
        }
    }

    private static int Inspect(int mode)
    {
        int before = trace;
        trace = trace * 10 + 2;
        GC.Collect();
        return before == 1 ? checked(mode + 1) : 0;
    }

    public static int Search(int mode)
    {
        trace = 0;
        try
        {
            return Below(int.MaxValue);
        }
        catch (OverflowException) when (Inspect(mode) > 1)
        {
            return trace * 10 + 4;
        }
        catch (ArithmeticException)
        {
            return trace * 10 + 5;
        }
    }

    public static int Unhandled(int value)
    {
        trace = 0;
        return Below(value);
    }

    public static int LastTrace(int _) => trace;
}
