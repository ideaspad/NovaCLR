using System;
using System.Reflection;
using Remote;

public static class Local
{
    private static int stored;
    public static int Counter;
    static Local() { Counter = 100; }
    public static int Number
    {
        get { Counter++; return stored - 2; }
        set { Counter++; stored = value + 11; }
    }
    public static object Payload { get; set; }
    public static int Fault
    {
        get { throw new FormatException("local"); }
        set { throw new ArgumentException("setter"); }
    }
}

public static class StaticChecks
{
    public static int Scalar(int x)
    {
        var p = typeof(Local).GetProperty("Number");
        p.SetValue(null, (short)-3);
        int before = Local.Counter;
        object boxed = p.GetValue("ignored");
        if (before < 101 || Local.Counter != before + 1 || (int)boxed != 6) return -1;
        p.SetValue(123, x);
        return (int)p.GetValue(null);
    }

    public static int Identity(int x)
    {
        var p = typeof(Local).GetProperty("Payload");
        object value = (short)-42;
        p.SetValue(null, value);
        GC.Collect();
        object observed = p.GetValue(null);
        p.SetValue("ignored", null);
        return ReferenceEquals(observed, value) && (short)observed == -42 && p.GetValue(42) == null ? x ^ 23 : -2;
    }

    public static int Foreign(int x)
    {
        var p = typeof(Shelf).GetProperty("Number");
        p.SetValue(null, (byte)7);
        if ((int)p.GetValue(9) != 23) return -3;
        p.SetValue("ignored", x);
        return (int)p.GetValue(null);
    }

    public static int Text(int x)
    {
        var p = typeof(Shelf).GetProperty("Title");
        p.SetValue("ignored", "oak");
        GC.Collect();
        string text = (string)p.GetValue(null);
        p.SetValue(null, null);
        return text == "oak" && p.GetValue(null) == null ? x ^ 29 : -4;
    }

    public static int Binding(int x)
    {
        var p = typeof(Shelf).GetProperty("Number");
        p.SetValue(null, 7);
        try { p.SetValue(null, "not int"); return -5; }
        catch (ArgumentException) { }
        try { p.GetValue(null, new object[] { 1 }); return -6; }
        catch (TargetParameterCountException) { }
        try { p.SetValue(null, true); return -7; }
        catch (ArgumentException) { }
        if ((int)p.GetValue(null) != 23) return -8;
        p.SetValue(42, null);
        return (int)p.GetValue(null) == 2 ? x ^ 31 : -9;
    }

    public static int RemoteFault(int x)
    {
        var p = typeof(Shelf).GetProperty("Fault");
        try { p.GetValue(null); return -10; }
        catch (TargetInvocationException e)
        {
            if (e.InnerException is not FormatException || e.InnerException.Message != "get") return -11;
        }
        try { p.SetValue(null, 0); return -12; }
        catch (TargetInvocationException e)
        {
            if (e.InnerException is not ArgumentException || e.InnerException.Message != "set") return -13;
        }
        try { p.GetValue(12, BindingFlags.DoNotWrapExceptions, null, null, null); return -14; }
        catch (FormatException e) { if (e.Message != "get") return -15; }
        try { p.SetValue("ignored", 0, BindingFlags.DoNotWrapExceptions, null, null, null); return -16; }
        catch (ArgumentException e) { if (e.Message != "set") return -17; }
        p.SetValue(null, 35);
        var number = typeof(Shelf).GetProperty("Number");
        return x ^ (int)number.GetValue(null);
    }

    public static int LocalFault(int x)
    {
        var p = typeof(Local).GetProperty("Fault");
        try { p.GetValue(1); return -18; }
        catch (TargetInvocationException e)
        {
            if (e.InnerException is not FormatException) return -19;
        }
        try { p.SetValue(null, 0); return -20; }
        catch (TargetInvocationException e)
        {
            if (e.InnerException is not ArgumentException) return -21;
        }
        try { p.SetValue(1, 2, BindingFlags.DoNotWrapExceptions, null, null, null); return -22; }
        catch (ArgumentException e) { if (e.Message != "setter") return -23; }
        return x ^ 41;
    }

    public static int Share(int x)
    {
        var p = typeof(Shelf).GetProperty("Shared");
        p.SetValue("ignored", 64, BindingFlags.Public | BindingFlags.Static, null, null, null);
        if (Shelf.Published != 59) return -24;
        Shelf.Published = x;
        return (int)p.GetValue(2, BindingFlags.Public | BindingFlags.Static, null, null, null);
    }

    public static void Main()
    {
        foreach (var method in typeof(StaticChecks).GetMethods())
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            var call = method.CreateDelegate<Func<int, int>>();
            Console.Write("StaticChecks\t" + method.Name);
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
        var p = typeof(Shelf).GetProperty("Fault");
        p.SetValue(null, 0, BindingFlags.DoNotWrapExceptions, null, null, null);
        return -1;
    }

    public static int Wrapped(int x)
    {
        return (int)typeof(Shelf).GetProperty("Fault").GetValue(null);
    }

    public static int Restricted(int x)
    {
        typeof(Shelf).GetProperty("Restricted").SetValue(null, x);
        return -1;
    }
}
