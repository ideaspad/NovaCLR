using System;
using System.Runtime.CompilerServices;

public static class FilterOwner
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Nested(Func<int, int> sample, int x)
    {
        GC.Collect();
        return sample(x);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Inner(int x) => 61 / x;

    private static int Reenter(int x)
    {
        try
        {
            return Inner(x);
        }
        catch (DivideByZeroException)
        {
            GC.Collect();
            throw;
        }
    }

    public static int Relay(int x)
    {
        ReadOnlySpan<float> held = new float[] { x & 31, 19 };
        var sample = new Func<int, int>(Borrow.FilterLeaf.Sample);
        try
        {
            return Borrow.FilterLeaf.Dispatch(new Func<int, int>(Reenter), 0);
        }
        catch (DivideByZeroException) when (sample(x) == Nested(sample, x))
        {
            return sample(x) ^ (int)held[1];
        }
    }

    public static int Route(int x)
    {
        ReadOnlySpan<float> held = new float[] { x & 31, 19 };
        var divide = new Func<int, int>(Borrow.FilterLeaf.Divide);
        var sample = new Func<int, int>(Borrow.FilterLeaf.Sample);
        try
        {
            return divide(0);
        }
        catch (DivideByZeroException) when (sample(x) == Nested(sample, x))
        {
            return sample(x) ^ (int)held[0];
        }
    }

    private static int seen;

    private static void First(object sender, System.Runtime.ExceptionServices.FirstChanceExceptionEventArgs error)
    {
        if (seen != 0) return;
        seen = 1;
        var sample = new Func<int, int>(Borrow.FilterLeaf.Sample);
        var divide = new Func<int, int>(Borrow.FilterLeaf.Divide);
        try
        {
            seen = divide(0);
        }
        catch (DivideByZeroException) when (sample(seen) == sample(seen))
        {
            seen = sample(seen);
        }
    }

    public static int Watch(int x)
    {
        seen = 0;
        var domain = AppDomain.CurrentDomain;
        var observer = new EventHandler<System.Runtime.ExceptionServices.FirstChanceExceptionEventArgs>(First);
        var divide = new Func<int, int>(Borrow.FilterLeaf.Divide);
        var sample = new Func<int, int>(Borrow.FilterLeaf.Sample);
        domain.FirstChanceException += observer;
        try
        {
            return divide(0);
        }
        catch (DivideByZeroException) when (sample(x) == Nested(sample, x))
        {
            return sample(x) ^ seen;
        }
        finally
        {
            domain.FirstChanceException -= observer;
        }
    }

}
