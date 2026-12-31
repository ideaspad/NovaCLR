using System;

namespace Nova.InitTests;

public static class Failing
{
    private static int value;

    static Failing()
    {
        Probe.Runs++;
        value = 7;
        Probe.Seen = Read(0);
        Probe.Order = 1;
        try
        {
            value = checked(Probe.Maximum() + 1);
        }
        finally
        {
            Probe.Order = 2;
        }
    }

    public static int Read(int add) => value + add;
}

public static class Enclosing
{
    private static int value;

    static Enclosing()
    {
        Probe.OuterRuns++;
        value = Failing.Read(1);
    }

    public static int Read(int add) => value + add;
}

public static class Probe
{
    internal static int Runs;
    internal static int Seen;
    internal static int Order;
    internal static int OuterRuns;

    internal static int Maximum() => int.MaxValue;

    private static int Revisit()
    {
        try
        {
            return Failing.Read(1);
        }
        catch (TypeInitializationException)
        {
            GC.Collect();
            return Order;
        }
    }

    public static int Catch(int input)
    {
        try
        {
            return Failing.Read(input);
        }
        catch (OverflowException)
        {
            return -1;
        }
        catch (TypeInitializationException wrapper) when (Revisit() == 2)
        {
            if (wrapper.TypeName is null || wrapper.InnerException is not OverflowException ||
                wrapper.HResult != unchecked((int)0x80131534))
                return -2;
            return Runs * 100 + Seen * 10 + Order;
        }
    }

    public static int Escape(int input) => Failing.Read(input);

    public static int Nested(int input)
    {
        try
        {
            return Enclosing.Read(input);
        }
        catch (TypeInitializationException outer)
        {
            if (outer.InnerException is not TypeInitializationException inner ||
                inner.InnerException is not OverflowException)
                return -3;
            return OuterRuns * 1000 + Runs * 100 + Seen * 10 + Order;
        }
    }
}
