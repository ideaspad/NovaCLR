using System;
using System.Reflection;
using Remote;

public static class Closed
{
    public static int Order(int x)
    {
        int before = Events.Runs;
        var pi = typeof(Cell<int>).GetProperty("Number");
        var ps = typeof(Cell<string>).GetProperty("Number");
        if (Events.Runs != before) return -1;
        int s = (int)ps.GetValue(5);
        if (Events.Runs != (before == 0 ? 1 : 2) || s != (before == 0 ? 10 : 26)) return -2;
        int i = (int)pi.GetValue(null);
        if (i != (before == 0 ? 20 : 8) || Events.Runs != 2) return -3;
        pi.SetValue(null, (short)5);
        ps.SetValue(null, (byte)23);
        if ((int)pi.GetValue(null) != 8 || (int)ps.GetValue(null) != 26) return -4;
        return x ^ (s * 10 + i);
    }

    public static int Typed(int x)
    {
        var pi = typeof(Cell<int>).GetProperty("Payload");
        var ps = typeof(Cell<string>).GetProperty("Payload");
        if (pi.PropertyType != typeof(int) || ps.PropertyType != typeof(string)) return -5;
        pi.SetValue(null, (short)-7);
        ps.SetValue(null, "jade");
        GC.Collect();
        if ((int)pi.GetValue(null) != -7 || (string)ps.GetValue(null) != "jade") return -6;
        pi.SetValue(null, null);
        ps.SetValue(null, null);
        return (int)pi.GetValue(null) == 0 && ps.GetValue(null) == null ? x ^ 41 : -7;
    }

    public static int Mixed(int x)
    {
        var pi = typeof(Cell<int>).GetProperty("Stamp");
        var ps = typeof(Cell<string>).GetProperty("Stamp");
        Cell<int>.Direct = 23;
        Cell<string>.Direct = 7;
        int i = (int)pi.GetValue(null);
        int s = (int)ps.GetValue(null);
        return x ^ (i + 3 * s);
    }

    public static int Plain(int x)
    {
        var pi = typeof(Slot<int>).GetProperty("Value");
        var ps = typeof(Slot<string>).GetProperty("Value");
        pi.SetValue(null, 51);
        ps.SetValue(null, "ink");
        try { ps.SetValue(null, 19); return -8; }
        catch (ArgumentException) { }
        try { pi.SetValue(null, "99"); return -9; }
        catch (ArgumentException) { }
        GC.Collect();
        return (string)ps.GetValue(null) == "ink" ? x ^ (int)pi.GetValue(null) : -10;
    }

    public static int Failure(int x)
    {
        int before = Events.Attempts;
        var pi = typeof(Retry<int>).GetProperty("Number");
        var ps = typeof(Retry<string>).GetProperty("Number");
        if (Events.Attempts != before) return -11;
        Exception reason;
        try { pi.GetValue(null); return -12; }
        catch (TargetInvocationException e)
        {
            reason = e.InnerException;
            if (reason is not TypeInitializationException || reason.InnerException is not FormatException ||
                reason.InnerException.Message != "first") return -13;
        }
        if (Events.Attempts != (before == 0 ? 1 : 2)) return -14;
        int next = (int)ps.GetValue(null);
        try { pi.GetValue(null); return -15; }
        catch (TargetInvocationException e)
        {
            if (!ReferenceEquals(reason, e.InnerException)) return -16;
        }
        return Events.Attempts == 2 ? x ^ next : -17;
    }

    public static void Main()
    {
        foreach (var method in typeof(Closed).GetMethods())
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            var call = method.CreateDelegate<Func<int, int>>();
            Console.Write("Closed\t" + method.Name);
            foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + call(x));
            Console.WriteLine();
        }
    }
}
