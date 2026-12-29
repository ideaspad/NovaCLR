using System;
using System.Reflection;
using Setup;

public static class Start
{
    public static int Read(int x)
    {
        int before = Counts.Read;
        var p = typeof(ReadFirst).GetProperty("Number");
        if (Counts.Read != before) return -1;
        int first = (int)p.GetValue(null);
        if (Counts.Read != 1 || first != (before == 0 ? 21 : 17)) return -2;
        p.SetValue("ignored", (short)5);
        int second = (int)p.GetValue(null);
        return Counts.Read == 1 && second == 17 ? x ^ first : -3;
    }

    public static int Write(int x)
    {
        int before = Counts.Write;
        var p = typeof(WriteFirst).GetProperty("Number");
        try { p.SetValue(null, true); return -4; }
        catch (ArgumentException) { }
        try { p.GetValue(null, new object[] { 1 }); return -5; }
        catch (TargetParameterCountException) { }
        if (Counts.Write != before) return -6;
        p.SetValue(null, (byte)3);
        int value = (int)p.GetValue(null);
        return Counts.Write == 1 ? x ^ value : -7;
    }

    public static int NoField(int x)
    {
        int before = Counts.Constant;
        var p = typeof(Constant).GetProperty("Number");
        if (Counts.Constant != before) return -8;
        int first = (int)p.GetValue(null);
        int second = (int)p.GetValue(new object());
        return Counts.Constant == 1 && first == 31 ? x ^ second : -9;
    }

    public static int Relaxed(int x)
    {
        int before = Counts.Delayed;
        var p = typeof(Deferred).GetProperty("Literal");
        if ((int)p.GetValue(null) != 7 || Counts.Delayed != before) return -10;
        var q = typeof(Deferred).GetProperty("Value");
        int value = (int)q.GetValue(null);
        return Counts.Delayed == 1 ? x ^ value : -11;
    }

    public static int Failure(int x)
    {
        int before = Counts.Failed;
        var p = typeof(Broken).GetProperty("Number");
        try { p.SetValue(null, "invalid"); return -12; }
        catch (ArgumentException) { }
        if (Counts.Failed != before) return -13;
        Exception cause;
        try { p.GetValue(null); return -14; }
        catch (TargetInvocationException e)
        {
            cause = e.InnerException;
            if (cause is not TypeInitializationException || cause.InnerException is not FormatException ||
                cause.InnerException.Message != "seed") return -15;
        }
        GC.Collect();
        try { p.SetValue(null, 8); return -16; }
        catch (TargetInvocationException e)
        {
            if (!ReferenceEquals(cause, e.InnerException)) return -17;
        }
        try { p.GetValue(null, BindingFlags.DoNotWrapExceptions, null, null, null); return -18; }
        catch (TypeInitializationException e)
        {
            if (!ReferenceEquals(cause, e) || !ReferenceEquals(cause.InnerException, e.InnerException)) return -19;
        }
        return Counts.Failed == 1 ? x ^ 61 : -20;
    }

    public static int Shared(int x)
    {
        var p = typeof(Bridge).GetProperty("Number");
        if (Bridge.Published != 90 || Counts.Shared != 1) return -21;
        int first = (int)p.GetValue(null);
        p.SetValue(null, 51);
        if (Bridge.Published != 44 || Counts.Shared != 1) return -22;
        Bridge.Published = 90;
        return x ^ first;
    }

    public static void Main()
    {
        foreach (var method in typeof(Start).GetMethods())
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            var call = method.CreateDelegate<Func<int, int>>();
            Console.Write("Start\t" + method.Name);
            foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + call(x));
            Console.WriteLine();
        }
    }
}

public static class Escapes
{
    public static int Unwrapped(int x)
    {
        var p = typeof(Broken).GetProperty("Number");
        return (int)p.GetValue(null, BindingFlags.DoNotWrapExceptions, null, null, null);
    }

    public static int Wrapped(int x)
    {
        typeof(Broken).GetProperty("Number").SetValue("ignored", x);
        return -1;
    }

    public static int Recovery(int x)
    {
        var p = typeof(Constant).GetProperty("Number");
        return Counts.Failed == 1 ? x ^ (int)p.GetValue(null) : -1;
    }
}
