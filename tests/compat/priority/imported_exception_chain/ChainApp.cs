using System;
using System.Reflection;
using Cell = Foreign.Cell<int>;

public static class ChainApp
{
    private static int log;
    private const BindingFlags Direct = BindingFlags.DoNotWrapExceptions;

    private static bool Observe(int n)
    {
        log = log * 100 + n;
        return true;
    }

    private static bool Nested(int n)
    {
        Observe(n);
        var next = new Cell();
        var method = typeof(Cell).GetMethod(nameof(Cell.Replace))!;
        try { method.Invoke(next, new object[] { 1 }); }
        catch (TargetInvocationException e) when (e.InnerException is OverflowException)
        {
            return Observe(next.Stage());
        }
        return false;
    }

    public static int Replace(int x)
    {
        log = 0;
        var source = new Cell();
        var call = typeof(Cell).GetMethod(nameof(Cell.Replace))!.CreateDelegate<Func<int, int>>(source);
        try { return call(1); }
        catch (NullReferenceException) when (Observe(source.Stage())) { return -1; }
        catch (OverflowException) when (Observe(source.Stage()))
        {
            return x ^ (log * 100 + call(0));
        }
    }

    public static int Reentry(int x)
    {
        log = 0;
        var source = new Cell();
        Func<int, int> call = source.Replace;
        try { return call(1); }
        catch (NullReferenceException) when (Nested(source.Stage())) { return -1; }
        catch (OverflowException) when (Observe(source.Stage()))
        {
            return x ^ (log * 100 + call(0));
        }
    }

    private static bool ThrowingFilter(Exception original, int stage)
    {
        original.HelpLink = "first";
        log = stage;
        GC.Collect();
        var target = new Cell();
        var method = typeof(Cell).GetMethod(nameof(Cell.Replace))!;
        try { method.Invoke(target, Direct, null, new object[] { 1 }, null); }
        finally { Observe(target.Stage()); }
        return false;
    }

    public static int RejectedFilter(int x)
    {
        log = 0;
        var source = new Cell();
        Func<int, int> call = source.Leave;
        try { return call(1); }
        catch (NullReferenceException fault) when (ThrowingFilter(fault, source.Stage())) { return -1; }
        catch (NullReferenceException fault) when (fault.HelpLink != null && Observe(source.Stage()))
        {
            return x ^ (log * 100 + call(0));
        }
    }

    public static int Ordinary(int x)
    {
        var source = new Foreign.Ordinary();
        var method = typeof(Foreign.Ordinary).GetMethod(nameof(Foreign.Ordinary.Run))!;
        var call = method.CreateDelegate<Func<int, int>>(source);
        var result = (int)method.Invoke(source, new object[] { 2 })!;
        return x ^ (result * 100 + call(0));
    }

    public static int Keep(int x)
    {
        var source = new Cell();
        var method = typeof(Cell).GetMethod(nameof(Cell.Keep))!;
        try { method.Invoke(source, Direct, null, new object[] { 1 }, null); }
        catch (NullReferenceException)
        {
            return x ^ (int)method.Invoke(source, new object[] { 0 })!;
        }
        return -1;
    }

    public static int Guard(int x)
    {
        var source = new Cell();
        var method = typeof(Cell).GetMethod(nameof(Cell.Guard))!;
        var call = method.CreateDelegate<Func<int, int>>(source);
        int left = call(x);
        int right = (int)method.Invoke(source, new object[] { x })!;
        return left == right ? left ^ source.Stage() : -1;
    }

    public static int Swap(int x)
    {
        var source = new Foreign.Ordinary();
        var method = typeof(Foreign.Ordinary).GetMethod(nameof(Foreign.Ordinary.Swap))!;
        try { method.Invoke(source, new object[] { 1 }); }
        catch (TargetInvocationException e) when (e.InnerException is ArgumentException)
        {
            return x ^ (int)method.Invoke(source, new object[] { 0 })!;
        }
        return -1;
    }

    public static int Probe(int x)
    {
        var source = new Cell();
        var method = typeof(Cell).GetMethod(nameof(Cell.Probe))!;
        try { method.Invoke(source, new object[] { 1 }); }
        catch (TargetInvocationException e) when (e.InnerException is NullReferenceException)
        {
            return x ^ source.Stage();
        }
        return -1;
    }

    public static void Main()
    {
        foreach (var method in typeof(ChainApp).GetMethods())
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            var call = method.CreateDelegate<Func<int, int>>();
            Console.Write("ChainApp\t" + method.Name);
            foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + call(x));
            Console.WriteLine();
        }
    }
}
