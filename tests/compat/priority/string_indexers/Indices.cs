using System;
using System.Reflection;
using Remote;

public sealed class LocalGrid : Grid
{
    public override int this[string key, int position]
    {
        get
        {
            GC.Collect();
            Seen = key;
            Calls++;
            return Data + 3 * position;
        }
        set
        {
            GC.Collect();
            Seen = key;
            Calls++;
            Data = value + position * 7;
        }
    }
}

public sealed class Store
{
    public string Seen;
    public object Saved;
    public object this[string key]
    {
        get { Seen = key; return Saved; }
        set { Seen = key; Saved = value; }
    }
}

public sealed class DoubleLabel
{
    public string First, Second;
    public int this[string first, int offset, string second]
    {
        get
        {
            First = first;
            Second = second;
            if (offset == 0) throw new FormatException("offset");
            return offset;
        }
    }
}

public static class Indices
{
    public static int Virtual(int x)
    {
        var p = typeof(Grid).GetProperty("Item");
        var a = new Grid();
        var b = new Mirror();
        var c = new LocalGrid();
        object[] keys = { "first", (short)3 };
        p.SetValue(a, (byte)11, keys);
        p.SetValue(b, (byte)11, keys);
        p.SetValue(c, (byte)11, keys);
        if (a.Data != 17 || b.Data != 26 || c.Data != 32 || (short)keys[1] != 3 ||
            a.Seen != "first" || b.Seen != "first" || c.Seen != "first") return -1;
        keys[0] = "next";
        keys[1] = (short)(x - 2);
        object first = p.GetValue(a, keys);
        object second = p.GetValue(b, keys);
        object third = p.GetValue(c, keys);
        if (a.Calls != 2 || b.Calls != 2 || c.Calls != 2 ||
            !ReferenceEquals(a.Seen, keys[0]) || !ReferenceEquals(b.Seen, keys[0]) ||
            !ReferenceEquals(c.Seen, keys[0]) || (short)keys[1] != (short)(x - 2)) return -2;
        return x ^ ((int)first + (int)second * 3 + (int)third * 5);
    }

    public static int Nulls(int x)
    {
        var p = typeof(Grid).GetProperty("Item");
        var c = new Mirror();
        object[] keys = { null, null };
        p.SetValue(c, null, keys);
        if (c.Data != 0 || c.Seen != null || c.Calls != 1) return -3;
        keys[0] = "";
        int result = (int)p.GetValue(c, keys);
        return c.Seen == "" && keys[1] == null && result == 0 ? x ^ 17 : -4;
    }

    public static int Single(int x)
    {
        var p = typeof(Store).GetProperty("Item");
        var c = new Store();
        object box = (short)43;
        object[] keys = { "left" };
        p.SetValue(c, box, keys);
        if (c.Seen != "left") return -5;
        GC.Collect();
        keys[0] = "right";
        object result = p.GetValue(c, keys);
        return c.Seen == "right" && ReferenceEquals(result, box) ? x ^ (short)result : -6;
    }

    public static int Defaults(int x)
    {
        var p = typeof(Labels).GetProperty("Item");
        var c = new Labels();
        object[] keys = { 7, Type.Missing };
        p.SetValue(c, "payload", keys);
        if (keys[1] != Type.Missing || c.Seen != "amber" || c.Text != "payload") return -7;
        string result = (string)p.GetValue(c, keys);
        GC.Collect();
        return result == "payload" && (string)keys[1] == "amber" ? x ^ 47 : -8;
    }

    public static int Reject(int x)
    {
        var p = typeof(Grid).GetProperty("Item");
        var c = new Mirror();
        try { p.GetValue(c, new object[] { "one" }); return -9; }
        catch (TargetParameterCountException) { }
        try { p.SetValue(c, 7, new object[] { 1, 2 }); return -10; }
        catch (ArgumentException) { }
        try { p.SetValue(c, 7, new object[] { "one", "two" }); return -11; }
        catch (ArgumentException) { }
        try { p.GetValue(c, new object[] { "one", true }); return -12; }
        catch (ArgumentException) { }
        try { p.GetValue(c, new object[] { Type.Missing, 2 }); return -13; }
        catch (ArgumentException) { }
        try { p.SetValue(c, "wrong", new object[] { "good", 3 }); return -14; }
        catch (ArgumentException) { }
        if (c.Calls != 0 || c.Seen != null || c.Data != 0) return -15;
        p.SetValue(c, 13, new object[] { "recovered", 8 });
        return c.Seen == "recovered" && c.Calls == 1 ? x ^ c.Data : -16;
    }

    public static int Fault(int x)
    {
        var p = typeof(DoubleLabel).GetProperty("Item");
        var c = new DoubleLabel();
        object[] keys = { "start", 0, "finish" };
        try { p.GetValue(c, keys); return -17; }
        catch (TargetInvocationException e)
        {
            if (e.InnerException is not FormatException || c.First != "start" || c.Second != "finish") return -18;
        }
        try { p.GetValue(c, BindingFlags.DoNotWrapExceptions, null, keys, null); return -19; }
        catch (FormatException e) { if (e.Message != "offset") return -20; }
        keys[0] = "new";
        keys[1] = 59;
        int n = (int)p.GetValue(c, keys);
        return c.First == "new" && c.Second == "finish" ? x ^ n : -21;
    }

    public static void Main()
    {
        foreach (var method in typeof(Indices).GetMethods())
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            var call = method.CreateDelegate<Func<int, int>>();
            Console.Write("Indices\t" + method.Name);
            foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + call(x));
            Console.WriteLine();
        }
    }
}
