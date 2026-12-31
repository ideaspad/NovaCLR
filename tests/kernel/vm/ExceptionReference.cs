using System;
using Nova.Tests;

static class ExceptionReference
{
    private static void Check(string name, int value, int expected)
    {
        if (value != expected)
            throw new InvalidOperationException(name);
        Console.WriteLine($"{name},{value}");
    }

    public static void Main()
    {
        Check("normal", KernelCases.Unwind(1), 13);
        Check("overflow", KernelCases.Unwind(int.MaxValue), 51);
        Check("accepted", CrossFrame.Search(1), 1234);
        Check("rejected", CrossFrame.Search(0), 1235);
        Check("filter-throw", CrossFrame.Search(int.MaxValue), 1235);
        try
        {
            CrossFrame.Unhandled(int.MaxValue);
            throw new InvalidOperationException("Expected overflow");
        }
        catch (OverflowException)
        {
            Check("unhandled-cleanup", CrossFrame.LastTrace(0), 13);
        }
        Check("reuse", CrossFrame.Unhandled(41), 42);
    }
}
