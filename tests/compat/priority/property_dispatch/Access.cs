using System;
using System.Reflection;
using Remote;

public sealed class Local : Record
{
    public override string this[int index]
    {
        get { Mark += index * 7; return Text; }
        set { Text = value; Mark = index * 11; }
    }
}

public sealed class Counter
{
    public int Mark;
    public string this[int row, int column]
    {
        get
        {
            try { throw new FormatException("get"); }
            finally { Mark = row + column; }
        }
        set
        {
            try { throw new ArgumentException("set"); }
            finally { Mark = row * column; }
        }
    }

    public int Number
    {
        get
        {
            try { throw new FormatException("plain"); }
            finally { Mark = 5; }
        }
        set
        {
            try { throw new ArgumentException("plain"); }
            finally { Mark = value; }
        }
    }
}

public static class Access
{
    private const BindingFlags Direct = BindingFlags.Instance | BindingFlags.Public | BindingFlags.DoNotWrapExceptions;

    public static int Title(int x)
    {
        var p = typeof(Record).GetProperty("Title");
        var receiver = new Replica();
        p.SetValue(receiver, "red");
        GC.Collect();
        var text = (string)p.GetValue(receiver);
        if (text != "red" || receiver.Mark != 18) return -1;
        p.SetValue(receiver, null);
        return p.GetValue(receiver) == null ? x ^ receiver.Mark : -2;
    }

    public static int Mixed(int x)
    {
        var p = typeof(Record).GetProperty("Item");
        var a = new Record();
        var b = new Replica();
        var c = new Local();
        var index = new object[] { (short)2 };
        p.SetValue(a, "base", index);
        p.SetValue(b, "remote", index);
        p.SetValue(c, "caller", index);
        index[0] = 3;
        GC.Collect();
        if ((string)p.GetValue(a, index) != "base" || (string)p.GetValue(b, index) != "remote" ||
            (string)p.GetValue(c, index) != "caller") return -3;
        return x ^ (a.Mark + 3 * b.Mark + 5 * c.Mark);
    }

    public static int Identity(int x)
    {
        var p = typeof(Replica).GetProperty("Payload");
        var receiver = new Replica();
        object saved = new Counter();
        p.SetValue(receiver, saved);
        GC.Collect();
        if (!ReferenceEquals(p.GetValue(receiver), saved)) return -4;
        p.SetValue(receiver, x);
        GC.Collect();
        return (int)p.GetValue(receiver) ^ 9;
    }

    public static int Reject(int x)
    {
        var p = typeof(Record).GetProperty("Title");
        var receiver = new Replica();
        try { p.SetValue(new Counter(), x); return -5; }
        catch (TargetException) { }
        try { p.SetValue(receiver, x, new object[] { 5 }); return -6; }
        catch (TargetParameterCountException) { }
        try { p.SetValue(receiver, x); return -7; }
        catch (ArgumentException) { }
        if (receiver.Mark != 0) return -8;
        p.SetValue(receiver, "ok");
        return (string)p.GetValue(receiver) == "ok" ? x ^ (32 + receiver.Mark) : -9;
    }

    public static int GetIndex(int x)
    {
        var p = typeof(Counter).GetProperty("Item");
        var c = new Counter();
        try { p.GetValue(c, Direct, null, new object[] { 3, 4 }, null); }
        catch (FormatException) when (c.Mark == 0) { return x ^ c.Mark; }
        catch (FormatException) { return x ^ (16 + c.Mark); }
        return -10;
    }

    public static int SetIndex(int x)
    {
        var p = typeof(Counter).GetProperty("Item");
        var c = new Counter();
        try { p.SetValue(c, "go", Direct, null, new object[] { 3, 4 }, null); }
        catch (ArgumentException) when (c.Mark == 0) { return x ^ c.Mark; }
        catch (ArgumentException) { return x ^ (16 + c.Mark); }
        return -11;
    }

    public static int Get(int x)
    {
        var p = typeof(Counter).GetProperty("Number");
        var c = new Counter();
        try { p.GetValue(c, Direct, null, null, null); }
        catch (FormatException) when (c.Mark == 0) { return x ^ c.Mark; }
        catch (FormatException) { return x ^ (16 + c.Mark); }
        return -12;
    }

    public static int Set(int x)
    {
        var p = typeof(Counter).GetProperty("Number");
        var c = new Counter();
        try { p.SetValue(c, 8, Direct, null, null, null); }
        catch (ArgumentException) when (c.Mark == 0) { return x ^ c.Mark; }
        catch (ArgumentException) { return x ^ (16 + c.Mark); }
        return -13;
    }

    public static int Wrapped(int x)
    {
        var p = typeof(Fault).GetProperty("Text");
        var c = new Fault();
        try { p.GetValue(c); return -14; }
        catch (TargetInvocationException e)
        {
            if (e.InnerException is not FormatException || e.InnerException.Message != "remote read") return -15;
        }
        try { p.SetValue(c, "go"); return -16; }
        catch (TargetInvocationException e)
        {
            if (e.InnerException is not ArgumentException || e.InnerException.Message != "remote write") return -17;
        }
        try { p.GetValue(c, Direct, null, null, null); return -18; }
        catch (FormatException e) { if (e.Message != "remote read") return -19; }
        try { p.SetValue(c, "go", Direct, null, null, null); return -20; }
        catch (ArgumentException e) { if (e.Message != "remote write") return -21; }
        return x ^ c.Mark;
    }

    public static int Restricted(int x)
    {
        var p = typeof(Replica).GetProperty("Restricted");
        var c = new Replica();
        try { p.SetValue(c, x); }
        catch (ArgumentException) { return !p.CanWrite ? x ^ 31 : -22; }
        return -23;
    }

    public static int PreparedMethod(int x)
    {
        var method = typeof(Counter).GetMethod("get_Number");
        var c = new Counter();
        try { method.Invoke(c, BindingFlags.DoNotWrapExceptions, null, null, null); }
        catch (FormatException) when (c.Mark == 0) { return x ^ (32 + c.Mark); }
        return -24;
    }

    public static int FirstView(int x)
    {
        var p = typeof(First).GetProperty("Signal");
        var receiver = new First();
        try { p.GetValue(receiver, Direct, null, null, null); }
        catch (NullReferenceException) when (receiver.Mark == 0) { return x ^ receiver.Mark; }
        catch (NullReferenceException) { return x ^ (16 + receiver.Mark); }
        return -25;
    }

    public static int SecondView(int x)
    {
        var p = typeof(Second).GetProperty("Signal");
        var receiver = new Second();
        try { p.GetValue(receiver, Direct, null, null, null); }
        catch (NullReferenceException) when (receiver.Mark == 0) { return x ^ receiver.Mark; }
        catch (NullReferenceException) { return x ^ (16 + receiver.Mark); }
        return -26;
    }

    public static int Missing(int x)
    {
        var p = typeof(Record).GetProperty("Payload");
        var target = new Record();
        try { p.SetValue(target, Type.Missing); }
        catch (ArgumentException) { return target.Token == null ? x ^ 71 : -27; }
        return ReferenceEquals(target.Token, Type.Missing) ? x ^ 73 : -28;
    }

    public static int Defaults(int x)
    {
        var p = typeof(Scale).GetProperty("Item");
        var target = new Scale();
        object[] args = { 3, Type.Missing };
        p.SetValue(target, "value", args);
        if (target.Mark != 15 || args[1] != Type.Missing) return -29;
        args[0] = -1;
        try { p.GetValue(target, args); return -31; }
        catch (TargetInvocationException e)
        {
            if (e.InnerException is not InvalidOperationException || args[1] != Type.Missing) return -32;
        }
        args[0] = 3;
        var text = p.GetValue(target, args);
        GC.Collect();
        return (string)text == "value" && (int)args[1] == 5 ? x ^ target.Mark : -30;
    }

    public static void Main()
    {
        foreach (var method in typeof(Access).GetMethods())
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            var call = method.CreateDelegate<Func<int, int>>();
            Console.Write("Access\t" + method.Name);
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
        var p = typeof(Fault).GetProperty("Text");
        p.SetValue(new Fault(), "go", BindingFlags.DoNotWrapExceptions, null, null, null);
        return x;
    }

    public static int Wrapped(int x)
    {
        var p = typeof(Fault).GetProperty("Text");
        return ((string)p.GetValue(new Fault())).Length + x;
    }

    public static int Private(int x)
    {
        var p = typeof(Record).GetProperty("Restricted");
        p.SetValue(new Record(), x);
        return x;
    }
}
