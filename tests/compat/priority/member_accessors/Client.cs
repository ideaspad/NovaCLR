extern alias left;
extern alias right;
using System;
using System.Reflection;
using Origin = left::Distant.Origin;
using Branch = left::Distant.Branch;
using Twin = right::Distant.Branch;
using Plane = left::Distant.Plane;

public class View<T> : Branch { }
public class TwinView<T> : Twin { }
public class GridView<T> : Plane { }
public class Concrete : Branch
{
    public new int this[int index]
    {
        get => Cell + 41 * index;
        set => Cell = value + 19 * index;
    }
}
public class LocalView<T> : Concrete { }

public static partial class MemberAccessors
{
    public static int Indexed(int n)
    {
        var obj = new Branch();
        var item = typeof(View<int>).GetProperty("Item");
        item.SetValue(obj, n, new object[] { n + 3 });
        return (int)item.GetValue(obj, new object[] { n - 1 }) ^ obj.Cell;
    }

    public static int Hidden(int n)
    {
        var obj = new Branch();
        var item = typeof(View<string>).GetProperty("Item");
        var original = typeof(Origin).GetProperty("Item");
        item.SetValue(obj, n, new object[] { 7 });
        int a = (int)original.GetValue(obj, new object[] { n });
        original.SetValue(obj, a, new object[] { -3 });
        return (int)item.GetValue(obj, new object[] { 1 }) + obj.Cell;
    }

    public static int SameTokens(int n)
    {
        var first = new Branch();
        var second = new Twin();
        var a = typeof(View<int>).GetProperty("Item");
        var b = typeof(TwinView<int>).GetProperty("Item");
        a.SetValue(first, n + 5, new object[] { -7 });
        b.SetValue(second, n, new object[] { 3 });
        return (int)a.GetValue(first, new object[] { 1 }) * 3 +
               (int)b.GetValue(second, new object[] { n }) - second.Cell;
    }

    public static int Simple(int n)
    {
        var obj = new Branch();
        var inherited = typeof(View<int>).GetProperty("Plain");
        inherited.SetValue(obj, n);
        return (int)inherited.GetValue(obj) + obj.Cell;
    }

    public static int Read(int n)
    {
        var obj = new Branch();
        obj.Cell = n + 9;
        return (int)typeof(View<int>).GetProperty("ReadOnly").GetValue(obj, null);
    }

    public static int Pair(int n)
    {
        var obj = new Plane();
        var tile = typeof(GridView<int>).GetProperty("Tile");
        object[] args = { n, n - 1 };
        tile.SetValue(obj, n + 2, args);
        args[0] = n + 7;
        return (int)tile.GetValue(obj, args) ^ obj.Cell;
    }

    public static int Slot(int n)
    {
        var obj = new Branch();
        var item = typeof(View<string>).GetProperty("Item");
        item.SetValue(obj, n, BindingFlags.Default, null, new object[] { 9 }, null);
        return (int)item.GetValue(obj, BindingFlags.Default, null, new object[] { -3 }, null) - obj.Cell;
    }

    public static int Defaults(int n)
    {
        var obj = new Branch();
        var item = typeof(View<string>).GetProperty("Item");
        item.SetValue(obj, null, new object[] { n });
        return (int)item.GetValue(obj, new object[] { null }) ^ obj.Cell;
    }

    public static int Widen(int n)
    {
        var obj = new Branch();
        var item = typeof(View<string>).GetProperty("Item");
        item.SetValue(obj, (byte)n, new object[] { (short)n });
        return (int)item.GetValue(obj, new object[] { (char)n }) + obj.Cell;
    }

    public static int Derived(int n)
    {
        var obj = new Concrete();
        var plain = typeof(View<int>).GetProperty("Plain");
        plain.SetValue(obj, n);
        return (int)plain.GetValue(obj) ^ obj.Cell;
    }

    public static int LocalHidden(int n)
    {
        var obj = new Concrete();
        var local = typeof(LocalView<int>).GetProperty("Item");
        var foreign = typeof(View<string>).GetProperty("Item");
        if (local.DeclaringType != typeof(Concrete) || local.ReflectedType != typeof(LocalView<int>))
            return 0;
        local.SetValue(obj, n + 2, new object[] { -5 });
        int read = (int)foreign.GetValue(obj, new object[] { 7 });
        foreign.SetValue(obj, read, new object[] { n });
        return (int)local.GetValue(obj, new object[] { 1 }) + obj.Cell;
    }

    public static int PublicFlags(int n)
    {
        const BindingFlags flags = BindingFlags.Instance | BindingFlags.Public;
        var obj = new Branch();
        var item = typeof(View<string>).GetProperty("Item", flags);
        item.SetValue(obj, n, flags, null, new object[] { 1 }, null);
        return (int)item.GetValue(obj, flags, null, new object[] { n }, null) - obj.Cell;
    }

    public static int Recover(int n)
    {
        var obj = new Branch();
        var item = typeof(View<int>).GetProperty("Item");
        obj.Cell = n;
        try { item.SetValue(obj, "bad", new object[] { n }); }
        catch (ArgumentException) { return (int)item.GetValue(obj, new object[] { 3 }); }
        return -1;
    }

    public static int Wrapped(int n)
    {
        var obj = new Branch();
        var fault = typeof(View<int>).GetProperty("Fault");
        try { return (int)fault.GetValue(obj); }
        catch (TargetInvocationException error)
        {
            return error.InnerException is DivideByZeroException ? n ^ 29 : 1;
        }
    }

    public static int Inspect(int n)
    {
        var item = typeof(View<int>).GetProperty("Item");
        return item.DeclaringType == typeof(Branch) && item.ReflectedType == typeof(View<int>) &&
               item.GetMethod.DeclaringType == typeof(Branch) ? n + 41 : -1;
    }

    public static int Direct(int n)
    {
        var obj = new Branch();
        obj.Cell = n;
        return obj.Pair(1, n);
    }
}

public static partial class AccessorRejections
{
    public static int WrongTarget(int n) =>
        (int)typeof(View<int>).GetProperty("Item").GetValue(new Twin(), new object[] { n });

    public static int WrongCount(int n) =>
        (int)typeof(View<int>).GetProperty("Item").GetValue(new Branch(), new object[] { n, n + 1 });

    public static int MissingIndex(int n) =>
        (int)typeof(View<int>).GetProperty("Item").GetValue(new Branch());

    public static int NullTarget(int n) =>
        (int)typeof(View<int>).GetProperty("Item").GetValue(null, new object[] { n });

    public static int BadIndex(int n) =>
        (int)typeof(View<int>).GetProperty("Item").GetValue(new Branch(), new object[] { "bad" });

    public static int NoSetter(int n)
    {
        typeof(View<int>).GetProperty("ReadOnly").SetValue(new Branch(), n);
        return n;
    }

    public static int TargetFault(int n) =>
        (int)typeof(View<int>).GetProperty("Fault").GetValue(new Branch());

    public static int Restricted(int n)
    {
        var obj = new Branch();
        typeof(View<int>).GetProperty("Restricted").SetValue(obj, n);
        return obj.Cell;
    }

    public static int DirectPrivate(int n)
    {
        var obj = new Branch();
        typeof(Origin).GetProperty("Restricted").SetValue(obj, n);
        return obj.Cell;
    }

    public static int NonDefault(int n)
    {
        var obj = new Branch();
        var item = typeof(View<int>).GetProperty("Item");
        return (int)item.GetValue(obj, BindingFlags.OptionalParamBinding, null, new object[] { n }, null);
    }
}
