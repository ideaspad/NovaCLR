using System;
using Nova.InitTests;

static class InitializerReference
{
    private static void Check(string label, int value, int expected)
    {
        if (value != expected)
            throw new InvalidOperationException(label);
        Console.WriteLine($"{label},{value}");
    }

    private static TypeInitializationException Observe()
    {
        try
        {
            Probe.Escape(0);
        }
        catch (TypeInitializationException error)
        {
            if (error.TypeName == "Nova.InitTests.Failing" &&
                error.InnerException is OverflowException &&
                error.HResult == unchecked((int)0x80131534))
                return error;
        }
        throw new InvalidOperationException("missing initializer failure");
    }

    public static void Main()
    {
        Check("first", Probe.Catch(0), 172);
        var first = Observe();
        GC.Collect();
        Check("cached", Probe.Catch(1), 172);
        Check("same-wrapper", ReferenceEquals(first, Observe()) ? 1 : 0, 1);
        Check("nested", Probe.Nested(2), 1172);
        Check("nested-cached", Probe.Nested(3), 1172);
    }
}
