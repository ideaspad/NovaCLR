using System;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

public class Ledger
{
    public int Total { get; private set; }
    public Ledger(int seed) => Total = seed;

    public int Add(int delta = 7) => Total += delta;
    public int Require(int delta) => Total += delta;
    public int Plain([Optional] int delta) => Total += delta;
    public int Pair(int delta = 3, int scale = 2) => Total += delta * scale;
    public int Read() => Total;
    public void Stamp(int amount = 12) => Total += amount;
    public object Echo([Optional] object item) => item;
    public string Word(string text = "nova") => text;
    public int Nothing(object item = null) => Total += item == null ? 5 : 50;
    public int Money(decimal amount = -18.50m) => Total += amount < 0m ? 13 : 130;
    public int Date([Optional, DateTimeConstant(638999812345678901L)] DateTime when)
        => Total += when.Ticks == 638999812345678901L ? 17 : 170;
    public virtual int Charge(int delta = 4) => Total += delta;
    public int Fail(int amount = 9)
    {
        try
        {
            Total += amount;
            throw new InvalidOperationException();
        }
        finally { Total += 2; }
    }

    public int Nested(int first = 4)
    {
        Total += first;
        object[] args = { Type.Missing };
        var method = typeof(Ledger).GetMethod(nameof(Add));
        GC.Collect();
        return (int)method.Invoke(this, BindingFlags.OptionalParamBinding, null, args, null) + (int)args[0];
    }

    public int RecoverMissing(int step = 5)
    {
        object[] a = { Type.Missing };
        var method = typeof(Ledger).GetMethod(nameof(Require));
        try { return (int)method.Invoke(this, BindingFlags.OptionalParamBinding, null, a, null); }
        catch (ArgumentException e)
        {
            if (e.ParamName.Length == 0 || a[0] != Type.Missing) return Total;
            a[0] = step;
            return (int)method.Invoke(this, a);
        }
    }

    public int Recover(int step = 3)
    {
        Total += step;
        object[] args = { Missing.Value };
        try { return (int)typeof(Ledger).GetMethod(nameof(Fail)).Invoke(this, args); }
        catch (TargetInvocationException)
        {
            if (args[0] != Missing.Value) return Total - 1;
            GC.Collect();
            return (int)typeof(Ledger).GetMethod(nameof(Add)).Invoke(this, args);
        }
    }
}

public sealed class DoubleLedger : Ledger
{
    public DoubleLedger(int seed) : base(seed) { }
    public override int Charge(int delta = 19) => Add(delta * 2);
}

public static class InstanceOptionalCases
{
    public static int Ordinary(int x)
    {
        var book = new Ledger(x);
        object[] a = { Type.Missing };
        int y = (int)typeof(Ledger).GetMethod("Add").Invoke(book, a);
        return y == book.Total ? y + (int)a[0] : x;
    }
    public static int Flagged(int x)
    {
        var book = new Ledger(x);
        object[] a = { Missing.Value, Type.Missing };
        int y = (int)typeof(Ledger).GetMethod("Pair").Invoke(book, BindingFlags.OptionalParamBinding, null, a, null);
        GC.Collect();
        return y == book.Total ? y + (int)a[0] + (int)a[1] : x;
    }
    public static int Explicit(int x)
    {
        object[] a = { (short)-3, Missing.Value };
        int y = (int)typeof(Ledger).GetMethod("Pair").Invoke(new Ledger(x), a);
        return y + (short)a[0] + (int)a[1];
    }
    public static int NullValue(int x)
    {
        object[] a = { null };
        int y = (int)typeof(Ledger).GetMethod("Add").Invoke(new Ledger(x), a);
        return a[0] == null ? y + 23 : y;
    }
    public static int ReadProperty(int x)
    {
        var book = new Ledger(x);
        var method = typeof(Ledger).GetMethod("Add");
        var parameter = method.GetParameters()[0];
        int first = (int)parameter.DefaultValue;
        object[] a = { Missing.Value };
        int y = (int)method.Invoke(book, a);
        GC.Collect();
        var again = method.GetParameters()[0];
        if (!again.IsOptional || !parameter.HasDefaultValue || (int)again.RawDefaultValue != first) return x;
        return y + (int)parameter.DefaultValue + (int)a[0];
    }
    public static int MissingObject(int x)
    {
        var method = typeof(Ledger).GetMethod("Echo");
        var p = method.GetParameters()[0];
        object[] a = { p.DefaultValue };
        var y = method.Invoke(new Ledger(x), a);
        return y == Missing.Value && a[0] == Type.Missing && !p.HasDefaultValue ? x + 29 : x;
    }
    public static int Database(int x)
    {
        object[] a = { DBNull.Value };
        var y = typeof(Ledger).GetMethod("Echo").Invoke(new Ledger(x), a);
        return y == DBNull.Value && a[0] == y ? x + 31 : x;
    }
    public static int NullDefault(int x)
    {
        object[] a = { Type.Missing };
        int y = (int)typeof(Ledger).GetMethod("Nothing").Invoke(new Ledger(x), a);
        return a[0] == null ? y : x;
    }
    public static int Text(int x)
    {
        object[] a = { Type.Missing };
        string y = (string)typeof(Ledger).GetMethod("Word").Invoke(new Ledger(x), a);
        return x + y.Length + ((string)a[0]).Length;
    }
    public static int VoidCall(int x)
    {
        var book = new Ledger(x);
        object[] a = { Missing.Value };
        var result = typeof(Ledger).GetMethod("Stamp").Invoke(book, a);
        return result == null ? book.Total + (int)a[0] : x;
    }
    public static int Empty(int x)
    {
        return (int)typeof(Ledger).GetMethod("Read").Invoke(new Ledger(x), null) + 37;
    }
    public static int Required(int x)
    {
        var book = new Ledger(x);
        var method = typeof(Ledger).GetMethod("Require");
        var p = method.GetParameters()[0];
        object[] a = { Type.Missing };
        try { return (int)method.Invoke(book, a); }
        catch (ArgumentException error)
        {
            if (p.IsOptional || p.HasDefaultValue || p.DefaultValue != DBNull.Value ||
                p.RawDefaultValue != DBNull.Value || error.ParamName.Length == 0 || error.HResult >= 0 ||
                a[0] != Type.Missing) return x;
            a[0] = 41;
            return (int)method.Invoke(book, a);
        }
    }
    public static int NoConstant(int x)
    {
        var book = new Ledger(x);
        var method = typeof(Ledger).GetMethod("Plain");
        object[] a = { Missing.Value };
        try { return (int)method.Invoke(book, BindingFlags.OptionalParamBinding, null, a, null); }
        catch (ArgumentException)
        {
            if (a[0] != Type.Missing || method.GetParameters()[0].DefaultValue != Type.Missing) return x;
            a[0] = 43;
            return (int)method.Invoke(book, a);
        }
    }
    public static int Rollback(int x)
    {
        var book = new Ledger(x);
        var method = typeof(Ledger).GetMethod("Pair");
        object[] a = { Missing.Value, DBNull.Value };
        try { return (int)method.Invoke(book, a); }
        catch (ArgumentException)
        {
            if (a[0] != Missing.Value || a[1] != DBNull.Value || book.Total != x) return x;
            a[1] = 5;
            return (int)method.Invoke(book, a) + (int)a[0];
        }
    }
    public static int NullReceiver(int x)
    {
        var method = typeof(Ledger).GetMethod("Require");
        try { return (int)method.Invoke(null, null); }
        catch (TargetException) { return (int)method.Invoke(new Ledger(x), new object[] { 47 }); }
    }
    public static int WrongReceiver(int x)
    {
        var method = typeof(Ledger).GetMethod("Add");
        object[] a = { Type.Missing };
        try { return (int)method.Invoke(new object(), BindingFlags.OptionalParamBinding, null, a, null); }
        catch (TargetException) { return a[0] == Missing.Value ? (int)method.Invoke(new Ledger(x), a) : x; }
    }
    public static int TooFew(int x)
    {
        var book = new Ledger(x);
        var method = typeof(Ledger).GetMethod("Pair");
        try { return (int)method.Invoke(book, BindingFlags.OptionalParamBinding, null, new object[] { Missing.Value }, null); }
        catch (TargetParameterCountException) { return book.Total + 53; }
    }
    public static int Wrapped(int x)
    {
        var book = new Ledger(x);
        object[] a = { Type.Missing };
        try { return (int)typeof(Ledger).GetMethod("Fail").Invoke(book, a); }
        catch (TargetInvocationException e)
        {
            return e.InnerException is InvalidOperationException && a[0] == Missing.Value ? book.Total : x;
        }
    }
    public static int Direct(int x)
    {
        var book = new Ledger(x);
        object[] a = { Missing.Value };
        try
        {
            return (int)typeof(Ledger).GetMethod("Fail").Invoke(book,
                BindingFlags.OptionalParamBinding | BindingFlags.DoNotWrapExceptions, null, a, null);
        }
        catch (InvalidOperationException) { return a[0] == Type.Missing ? book.Total + 59 : x; }
    }
    public static int Nested(int x)
    {
        var book = new Ledger(x);
        object[] a = { Missing.Value };
        int y = (int)typeof(Ledger).GetMethod("Nested").Invoke(book, a);
        return y + (int)a[0];
    }
    public static int Recovery(int x)
    {
        var book = new Ledger(x);
        object[] a = { Type.Missing };
        int y = (int)typeof(Ledger).GetMethod("Recover").Invoke(book, a);
        return y == book.Total ? y + (int)a[0] : x;
    }
    public static int VirtualBase(int x)
    {
        var book = new DoubleLedger(x);
        object[] a = { Missing.Value };
        int y = (int)typeof(Ledger).GetMethod("Charge").Invoke(book, a);
        return y + (int)a[0];
    }
    public static int VirtualOverride(int x)
    {
        var book = new DoubleLedger(x);
        object[] a = { Missing.Value };
        int y = (int)typeof(DoubleLedger).GetMethod("Charge").Invoke(book, a);
        return y + (int)a[0];
    }
    public static int Inherited(int x)
    {
        var method = typeof(DoubleLedger).GetMethod("Add");
        object[] a = { Missing.Value };
        int y = (int)method.Invoke(new DoubleLedger(x), a);
        if (method.DeclaringType != typeof(Ledger) || method.ReflectedType != typeof(DoubleLedger)) return x;
        return y + (int)method.GetParameters()[0].DefaultValue;
    }
    public static int PropertyAfterInvoke(int x)
    {
        var book = new Ledger(x);
        var property = typeof(Ledger).GetProperty("Total");
        var method = typeof(Ledger).GetMethod("Add");
        object[] a = { Type.Missing };
        int before = (int)property.GetValue(book);
        int y = (int)method.Invoke(book, BindingFlags.OptionalParamBinding, null, a, null);
        GC.Collect();
        int after = (int)property.GetValue(book);
        return before == x && after == y ? after + (int)a[0] : x;
    }
    public static int PropertyAfterThrow(int x)
    {
        var book = new Ledger(x);
        var property = typeof(Ledger).GetProperty("Total");
        object[] a = { Missing.Value };
        try { return (int)typeof(Ledger).GetMethod("Fail").Invoke(book, a); }
        catch (TargetInvocationException)
        {
            if ((int)property.GetValue(book) != x + 11 || a[0] != Missing.Value) return x;
            typeof(Ledger).GetMethod("Add").Invoke(book, a);
            return (int)property.GetValue(book);
        }
    }
    public static int NestedRequired(int x)
    {
        object[] a = { Type.Missing };
        int y = (int)typeof(Ledger).GetMethod("RecoverMissing").Invoke(new Ledger(x), a);
        return y + (int)a[0];
    }
    public static int TwoTargets(int x)
    {
        var method = typeof(Ledger).GetMethod("Add");
        var first = new Ledger(x);
        var second = new Ledger(x + 13);
        object[] a = { Type.Missing };
        int y = (int)method.Invoke(first, a);
        GC.Collect();
        int z = (int)method.Invoke(second, a);
        return first.Total == y && second.Total == z && z - y == 13 ? z : x;
    }
    public static int DecimalAttribute(int x)
    {
        var book = new Ledger(x);
        var method = typeof(Ledger).GetMethod("Money");
        object[] a = { Missing.Value };
        int y = (int)method.Invoke(book, a);
        GC.Collect();
        if ((decimal)a[0] >= 0m || (decimal)method.GetParameters()[0].RawDefaultValue >= 0m) return x;
        return (int)method.Invoke(book, a) + (y == x + 13 ? 61 : 0);
    }
    public static int DateAttribute(int x)
    {
        var book = new Ledger(x);
        var method = typeof(Ledger).GetMethod("Date");
        var p = method.GetParameters()[0];
        object[] a = { Missing.Value };
        int y = (int)method.Invoke(book, BindingFlags.OptionalParamBinding, null, a, null);
        GC.Collect();
        return ((DateTime)a[0]).Ticks == ((DateTime)p.DefaultValue).Ticks && p.HasDefaultValue ? y : x;
    }
}
