using System;
using System.Reflection;
using System.Runtime.ExceptionServices;

public class Cell
{
    public int Mark;
    public static int Last;

    public int Fail(int value = 7)
    {
        try
        {
            GC.Collect();
            throw new InvalidOperationException();
        }
        finally { Mark = value; }
    }

    public int Empty()
    {
        try { throw new InvalidOperationException(); }
        finally { Mark = 13; }
    }

    public int Pair(int one, int two)
    {
        try { throw new InvalidOperationException(); }
        finally { Mark = one + two; }
    }

    public int Convert(int value)
    {
        try { throw new InvalidOperationException(); }
        finally { Mark = value; }
    }

    public int Wrapped()
    {
        try { throw new InvalidOperationException(); }
        finally { Mark = 3; }
    }

    public static int Static(int value)
    {
        try { throw new InvalidOperationException(); }
        finally { Last = value; }
    }

    public virtual int Slot()
    {
        try { throw new InvalidOperationException(); }
        finally { Mark = 4; }
    }

    public int Relay(object value)
    {
        try { throw (value as Exception)!; }
        finally { Mark = 6; }
    }

    public int Outer(int value)
    {
        try
        {
            var method = typeof(Cell).GetMethod(nameof(Inner))!;
            return (int)method.Invoke(this, BindingFlags.DoNotWrapExceptions, null, new object[] { value }, null)!;
        }
        finally { Mark += 2; }
    }

    public int Inner(int value)
    {
        try { throw new InvalidOperationException(); }
        finally { Mark = value; }
    }
}

public sealed class Child : Cell
{
    public override int Slot()
    {
        try { throw new InvalidOperationException(); }
        finally { Mark = 8; }
    }
}

public static class LocalChecks
{
    private const BindingFlags Direct = BindingFlags.DoNotWrapExceptions;
    private static int notifications;

    private static void First(object sender, FirstChanceExceptionEventArgs args)
    {
        if (args.Exception is not InvalidOperationException error) return;
        if (notifications == 0) error.HelpLink = "seen";
        else if (error.HelpLink != "seen") notifications += 100;
        ++notifications;
    }

    public static int Optional(int x)
    {
        var method = typeof(Cell).GetMethod(nameof(Cell.Fail))!;
        var cell = new Cell();
        object[] args = { Type.Missing };
        var domain = AppDomain.CurrentDomain;
        var listener = new EventHandler<FirstChanceExceptionEventArgs>(First);
        notifications = 0;
        domain.FirstChanceException += listener;
        try
        {
            try { method.Invoke(cell, Direct | BindingFlags.OptionalParamBinding, null, args, null); }
            catch (InvalidOperationException error) when (cell.Mark == 0)
            {
                return error.HelpLink == "seen" && args[0] == Type.Missing ? x ^ (notifications * 16 + cell.Mark) : -1;
            }
            catch (InvalidOperationException error)
            {
                return error.HelpLink == "seen" && args[0] == Type.Missing ? x ^ (notifications * 16 + 64 + cell.Mark) : -2;
            }
        }
        finally { domain.FirstChanceException -= listener; }
        return -3;
    }

    public static int Shared(int x) => Optional(x);

    public static int View(int x)
    {
        var method = typeof(Child).GetMethod(nameof(Child.Fail))!;
        var cell = new Child();
        try { method.Invoke(cell, Direct, null, new object[] { 11 }, null); }
        catch (InvalidOperationException) when (cell.Mark == 0) { return x ^ cell.Mark; }
        catch (InvalidOperationException) { return x ^ (16 + cell.Mark); }
        return -4;
    }

    public static int Empty(int x)
    {
        var method = typeof(Cell).GetMethod(nameof(Cell.Empty))!;
        var cell = new Cell();
        try { method.Invoke(cell, Direct, null, null, null); }
        catch (InvalidOperationException) when (cell.Mark == 0) { return x ^ cell.Mark; }
        catch (InvalidOperationException) { return x ^ (16 + cell.Mark); }
        return -5;
    }

    public static int Pair(int x)
    {
        var method = typeof(Cell).GetMethod(nameof(Cell.Pair))!;
        var cell = new Cell();
        try { method.Invoke(null, null); return -6; }
        catch (TargetException) { }
        try { method.Invoke(cell, null); return -7; }
        catch (TargetParameterCountException) { }
        try { method.Invoke(cell, Direct, null, new object[] { 7, 5 }, null); }
        catch (InvalidOperationException) when (cell.Mark == 0) { return x ^ cell.Mark; }
        catch (InvalidOperationException) { return x ^ (16 + cell.Mark); }
        return -8;
    }

    public static int Convert(int x)
    {
        var method = typeof(Cell).GetMethod(nameof(Cell.Convert))!;
        var cell = new Cell();
        try { method.Invoke(cell, new object[] { "bad" }); return -9; }
        catch (ArgumentException) { }
        try { method.Invoke(cell, Direct, null, new object[] { 9 }, null); }
        catch (InvalidOperationException) when (cell.Mark == 0) { return x ^ cell.Mark; }
        return -10;
    }

    public static int Wrapped(int x)
    {
        var method = typeof(Cell).GetMethod(nameof(Cell.Wrapped))!;
        var cell = new Cell();
        var domain = AppDomain.CurrentDomain;
        var listener = new EventHandler<FirstChanceExceptionEventArgs>(First);
        notifications = 0;
        domain.FirstChanceException += listener;
        try
        {
            try { method.Invoke(cell, null); }
            catch (TargetInvocationException error) when (cell.Mark == 3)
            {
                if (error.InnerException is InvalidOperationException e && e.HelpLink == "seen")
                    return x ^ (notifications * 16 + cell.Mark);
            }
        }
        finally { domain.FirstChanceException -= listener; }
        return -11;
    }

    public static int Static(int x)
    {
        var method = typeof(Cell).GetMethod(nameof(Cell.Static))!;
        Cell.Last = 0;
        try { method.Invoke(null, Direct, null, new object[] { 5 }, null); }
        catch (InvalidOperationException) when (Cell.Last == 0) { return x ^ Cell.Last; }
        catch (InvalidOperationException) { return x ^ (16 + Cell.Last); }
        return -12;
    }

    public static int Nested(int x)
    {
        var method = typeof(Cell).GetMethod(nameof(Cell.Outer))!;
        var cell = new Cell();
        var domain = AppDomain.CurrentDomain;
        var listener = new EventHandler<FirstChanceExceptionEventArgs>(First);
        notifications = 0;
        domain.FirstChanceException += listener;
        try
        {
            try { method.Invoke(cell, Direct, null, new object[] { 13 }, null); }
            catch (InvalidOperationException error) when (cell.Mark == 0)
            {
                return error.HelpLink == "seen" ? x ^ (notifications * 16 + cell.Mark) : -13;
            }
            catch (InvalidOperationException error)
            {
                return error.HelpLink == "seen" ? x ^ (notifications * 16 + 64 + cell.Mark) : -14;
            }
        }
        finally { domain.FirstChanceException -= listener; }
        return -15;
    }

    public static int Base(int x)
    {
        var method = typeof(Cell).GetMethod(nameof(Cell.Slot))!;
        var cell = new Cell();
        try { method.Invoke(cell, Direct, null, null, null); }
        catch (InvalidOperationException) when (cell.Mark == 0) { return x ^ cell.Mark; }
        catch (InvalidOperationException) { return x ^ (16 + cell.Mark); }
        return -16;
    }

    public static int Dispatch(int x)
    {
        var method = typeof(Cell).GetMethod(nameof(Cell.Slot))!;
        var cell = new Child();
        try { method.Invoke(cell, Direct, null, null, null); }
        catch (InvalidOperationException) when (cell.Mark == 0) { return x ^ cell.Mark; }
        catch (InvalidOperationException) { return x ^ (16 + cell.Mark); }
        return -17;
    }

    public static int Override(int x)
    {
        var method = typeof(Child).GetMethod(nameof(Child.Slot))!;
        var cell = new Child();
        try { method.Invoke(cell, Direct, null, null, null); }
        catch (InvalidOperationException) when (cell.Mark == 0) { return x ^ cell.Mark; }
        catch (InvalidOperationException) { return x ^ (16 + cell.Mark); }
        return -18;
    }

    public static int Identity(int x)
    {
        var method = typeof(Cell).GetMethod(nameof(Cell.Relay))!;
        var cell = new Cell();
        var original = new FormatException("payload");
        var args = new object[] { original };
        try { method.Invoke(cell, Direct, null, args, null); }
        catch (FormatException error) when (cell.Mark == 0)
        {
            GC.Collect();
            return ReferenceEquals(original, error) && ReferenceEquals(args[0], error) ? x ^ cell.Mark : -19;
        }
        catch (FormatException error)
        {
            GC.Collect();
            return ReferenceEquals(original, error) && ReferenceEquals(args[0], error) ? x ^ (16 + cell.Mark) : -20;
        }
        return -21;
    }

    public static void Main()
    {
        foreach (var method in typeof(LocalChecks).GetMethods())
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            var call = method.CreateDelegate<Func<int, int>>();
            Console.Write("LocalChecks\t" + method.Name);
            foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + call(x));
            Console.WriteLine();
        }
    }
}

public static class Escapes
{
    public static int Direct(int x)
    {
        var method = typeof(Cell).GetMethod(nameof(Cell.Fail))!;
        return (int)method.Invoke(new Cell(), BindingFlags.DoNotWrapExceptions, null, new object[] { x }, null)!;
    }

    public static int Wrapped(int x)
    {
        var method = typeof(Cell).GetMethod(nameof(Cell.Fail))!;
        return (int)method.Invoke(new Cell(), new object[] { x })!;
    }
}
