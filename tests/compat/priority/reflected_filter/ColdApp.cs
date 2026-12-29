extern alias Left;
extern alias Right;
using System;
using System.Reflection;
using System.Runtime.ExceptionServices;
using A = Left::Imported.Cell<int>;
using B = Right::Imported.Cell<int>;

public static class ColdApp
{
    private const BindingFlags Direct = BindingFlags.DoNotWrapExceptions;
    private static int events;

    private static void First(object sender, FirstChanceExceptionEventArgs args)
    {
        if (args.Exception is not NullReferenceException error) return;
        if (events == 0) error.HelpLink = "observed";
        else if (error.HelpLink == null) events += 100;
        ++events;
    }

    public static int Single(int x)
    {
        var method = typeof(A).GetMethod(nameof(A.Trip))!;
        var cell = new A(3);
        try { method.Invoke(cell, Direct, null, new object[] { 7 }, null); }
        catch (NullReferenceException) when (cell.Peek() == 3) { return x ^ cell.Peek(); }
        catch (NullReferenceException) { return x ^ (16 + cell.Peek()); }
        return -1;
    }

    public static int Across(int x) => Single(x);

    public static int Peer(int x)
    {
        var method = typeof(B).GetMethod(nameof(B.Trip))!;
        var cell = new B(3);
        var domain = AppDomain.CurrentDomain;
        var handler = new EventHandler<FirstChanceExceptionEventArgs>(First);
        events = 0;
        domain.FirstChanceException += handler;
        try
        {
            try { method.Invoke(cell, Direct, null, new object[] { 7 }, null); }
            catch (NullReferenceException error) when (cell.Peek() == 3)
            {
                return events == 1 && error.HelpLink != null ? x ^ cell.Peek() : -1;
            }
            catch (NullReferenceException error)
            {
                return events == 2 && error.HelpLink != null ? x ^ (16 + cell.Peek()) : -1;
            }
        }
        finally { domain.FirstChanceException -= handler; }
        return -1;
    }

    public static int Pair(int x)
    {
        var method = typeof(A).GetMethod(nameof(A.Pair))!;
        var cell = new A(3);
        try { method.Invoke(new B(7), null); return -1; }
        catch (TargetException) { }
        try { method.Invoke(cell, null); return -1; }
        catch (TargetParameterCountException) { }
        try { method.Invoke(cell, Direct, null, new object[] { 7, x }, null); }
        catch (NullReferenceException) when (cell.Peek() == 3) { return x ^ cell.Peek(); }
        catch (NullReferenceException) { return x ^ (16 + cell.Peek()); }
        return -1;
    }

    public static int Conversion(int x)
    {
        var method = typeof(A).GetMethod(nameof(A.Other))!;
        var cell = new A(3);
        try { method.Invoke(cell, new object[] { "bad" }); }
        catch (ArgumentException)
        {
            try { method.Invoke(cell, Direct, null, new object[] { 7 }, null); }
            catch (NullReferenceException) when (cell.Peek() == 3) { return x ^ cell.Peek(); }
        }
        return -1;
    }

    public static int Notification(int x)
    {
        var method = typeof(A).GetMethod(nameof(A.Wrapped))!;
        var cell = new A(3);
        var domain = AppDomain.CurrentDomain;
        var handler = new EventHandler<FirstChanceExceptionEventArgs>(First);
        int flags = 0;
        events = 0;
        domain.FirstChanceException += handler;
        try
        {
            try { method.Invoke(cell, new object[] { 5 }); }
            catch (TargetInvocationException fault)
            {
                if (fault.InnerException is NullReferenceException error && error.HelpLink != null && cell.Peek() == 5)
                    flags = events * 16;
            }
            events = 0;
            try { method.Invoke(cell, Direct, null, new object[] { 7 }, null); }
            catch (NullReferenceException) when (cell.Peek() == 5) { flags += events; }
        }
        finally { domain.FirstChanceException -= handler; }
        return x ^ (flags + cell.Peek());
    }

    public static void Main()
    {
        foreach (var method in typeof(ColdApp).GetMethods())
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            var call = method.CreateDelegate<Func<int, int>>();
            Console.Write("ColdApp\t" + method.Name);
            foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + call(x));
            Console.WriteLine();
        }
    }
}
