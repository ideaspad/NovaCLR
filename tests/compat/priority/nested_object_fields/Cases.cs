using System;
using System.Runtime.CompilerServices;

internal sealed class Item
{
    internal readonly int Code;
    internal Item(int code) => Code = code;
}

internal struct Leaf
{
    internal string Label;
    internal object[] Items;
    internal int[] Numbers;
}

internal struct Branch
{
    internal int Stamp;
    internal Leaf Data;
}

internal struct Root
{
    internal Branch Child;
}

public static class NestedFields
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Root Build(int x)
    {
        var leaf = new Leaf
        {
            Label = x < 0 ? "negative" : "positive",
            Items = new object[] { new Item(x), "marker" },
            Numbers = new int[] { x }
        };
        return new Root { Child = new Branch { Stamp = x, Data = leaf } };
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Check(Root root, int x)
    {
        GC.Collect();
        return root.Child.Stamp == x &&
            root.Child.Data.Label == (x < 0 ? "negative" : "positive") &&
            root.Child.Data.Numbers[0] == x &&
            ((Item)root.Child.Data.Items[0]).Code == x &&
            (string)root.Child.Data.Items[1] == "marker";
    }

    public static int Returned(int x)
    {
        return Check(Build(x), x) ? x ^ 11 : -2;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Root Rewrite(Root copy, int x)
    {
        copy.Child.Data.Items[1] = "changed";
        copy.Child.Data.Numbers[0] = x ^ 9;
        copy.Child.Data.Label = "new label";
        copy.Child.Data.Items = new object[] { new Item(x ^ 3) };
        GC.Collect();
        return copy;
    }

    public static int Copy(int x)
    {
        var first = Build(x);
        var second = Rewrite(first, x);
        GC.Collect();
        if (first.Child.Data.Label == second.Child.Data.Label ||
            first.Child.Data.Items == second.Child.Data.Items ||
            first.Child.Data.Numbers != second.Child.Data.Numbers) return -2;
        if ((string)first.Child.Data.Items[1] != "changed" || first.Child.Data.Numbers[0] != (x ^ 9)) return -3;
        if (((Item)first.Child.Data.Items[0]).Code != x ||
            ((Item)second.Child.Data.Items[0]).Code != (x ^ 3)) return -4;
        return x ^ 13;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Write(ref object[] slot, int x)
    {
        GC.Collect();
        slot = new object[] { new Item(x) };
    }

    public static int Borrow(int x)
    {
        var root = Build(x);
        ref var slot = ref root.Child.Data.Items;
        var first = root;
        root = default;
        if (slot != null) return -2;
        Write(ref slot, x ^ 5);
        if (!Check(first, x)) return -3;
        return ((Item)root.Child.Data.Items[0]).Code == (x ^ 5) ? x ^ 17 : -4;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<Item> Publish(ref Root root, int x)
    {
        var original = Build(x);
        root = original;
        return new WeakReference<Item>((Item)original.Child.Data.Items[0]);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Alive(WeakReference<Item> watch, ref Root root, int x)
    {
        GC.Collect();
        return watch.TryGetTarget(out var item) && item == root.Child.Data.Items[0] && item.Code == x;
    }

    public static int Release(int x)
    {
        Root root = default;
        var watch = Publish(ref root, x);
        if (!Alive(watch, ref root, x)) return -2;
        root.Child.Data.Items = null;
        GC.Collect();
        return !watch.TryGetTarget(out var old) && old == null ? x ^ 19 : -3;
    }

    public static int Covariant(int x)
    {
        Root root = default;
        var array = new Item[] { new Item(x) };
        root.Child.Data.Items = array;
        GC.Collect();
        try
        {
            root.Child.Data.Items[0] = "wrong";
            return -2;
        }
        catch (ArrayTypeMismatchException)
        {
            if (array[0].Code != x) return -3;
        }
        root.Child.Data.Items[0] = new Item(x ^ 7);
        GC.Collect(0);
        return array[0].Code == (x ^ 7) ? x ^ 23 : -4;
    }

    public static int NullThenWrite(int x)
    {
        Root root = default;
        try
        {
            return root.Child.Data.Items.Length;
        }
        catch (NullReferenceException)
        {
            Write(ref root.Child.Data.Items, x);
        }
        GC.Collect();
        return ((Item)root.Child.Data.Items[0]).Code ^ 29;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void WriteNumbers(ref int[] slot, int x) => slot = new int[] { x };

    // A second incompatible target lets the rejection probe distinguish
    // ref object[] from ref object, which also has no local TypeDef token.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void WriteObject(ref object slot, int x) => slot = new Item(x);

    public static int TwoSlots(int x)
    {
        Root root = default;
        Write(ref root.Child.Data.Items, x);
        WriteNumbers(ref root.Child.Data.Numbers, x ^ 5);
        GC.Collect();
        return ((Item)root.Child.Data.Items[0]).Code == x &&
            root.Child.Data.Numbers[0] == (x ^ 5) ? x ^ 31 : -2;
    }
}
