using System;

namespace TransferOrder;

public static class Copies
{
    private sealed class Item
    {
        public int Label;
        public Item(int label) => Label = label;
    }

    private sealed class Other { }

    private static Item[] Destination()
    {
        var values = new Item[7];
        for (int i = 0; i != 7; ++i)
            values[i] = new Item(i + 1);
        return values;
    }

    private static int Encode(Item[] values)
    {
        int result = 0;
        for (int i = 0; i != 7; ++i)
            result = result * 10 + (values[i] == null ? 0 : values[i].Label);
        return result;
    }

    private static object[] Candidates()
    {
        var values = new object[6];
        values[0] = new Other();
        values[1] = new Item(8);
        values[3] = new Item(9);
        values[4] = new Item(3);
        values[5] = new Other();
        return values;
    }

    private static bool Observe(object[] source, Item[] target, ref int before)
    {
        // Remove every source root before cleanup, including the valid prefix.
        for (int i = 0; i != 6; ++i)
            source[i] = null;
        GC.Collect();
        before = Encode(target);
        return true;
    }

    public static int FailureAt(int x)
    {
        var source = Candidates();
        source[1 + x] = new Other();
        var target = Destination();
        int before = 0;
        int during = 0;
        try
        {
            try { Array.Copy(source, 1, target, 2, 4); }
            finally
            {
                GC.Collect();
                during = Encode(target);
                target[0].Label = 6;
            }
        }
        catch (InvalidCastException) when (Observe(source, target, ref before))
        {
            GC.Collect();
            int after = Encode(target);
            if (during != before || after != before + 5000000)
                return -100;
            return before;
        }
        return -101;
    }

    public static int ReliableAt(int x)
    {
        var source = Candidates();
        source[1 + x] = new Other();
        var target = Destination();
        int before = 0;
        int during = 0;
        try
        {
            try { Array.ConstrainedCopy(source, 1, target, 2, 4); }
            finally
            {
                GC.Collect();
                during = Encode(target);
                target[0].Label = 6;
            }
        }
        catch (ArrayTypeMismatchException) when (Observe(source, target, ref before))
        {
            GC.Collect();
            int after = Encode(target);
            if (during != before || after != before + 5000000)
                return -102;
            return before;
        }
        return -103;
    }

    public static int Incompatible(int length)
    {
        var source = new Other[6];
        var target = Destination();
        try { Array.Copy(source, 1, target, 2, length); }
        catch (ArrayTypeMismatchException)
        {
            GC.Collect();
            return Encode(target);
        }
        return -104;
    }

    public static int ReliableValidElements(int length)
    {
        var source = Candidates();
        var target = Destination();
        try { Array.ConstrainedCopy(source, 1, target, 2, length); }
        catch (ArrayTypeMismatchException)
        {
            GC.Collect();
            return Encode(target);
        }
        return -105;
    }

    public static int ValidElements(int length)
    {
        var source = Candidates();
        var target = Destination();
        Array.Copy(source, 1, target, 2, length);
        for (int i = 0; i != 6; ++i)
            source[i] = null;
        GC.Collect();
        return Encode(target);
    }

    private static int ObserveOverlap(Item[] items, int to)
    {
        int first = items[to].Label;
        items[to].Label = 9;
        // A right shift preserves an alias to the first copied object at index 1.
        GC.Collect();
        int both = items[1].Label;
        items[to].Label = first;
        return Encode(items) * 10 + both;
    }

    public static int Overlap(int to)
    {
        var items = Destination();
        Array.Copy(items, 1, items, to, 4);
        return ObserveOverlap(items, to);
    }

    public static int ReliableOverlap(int to)
    {
        var items = Destination();
        Array.ConstrainedCopy(items, 1, items, to, 4);
        return ObserveOverlap(items, to);
    }

    public static int ReliableUp(int length)
    {
        var source = Destination();
        var objects = new object[7];
        Array.ConstrainedCopy(source, 1, objects, 2, length);
        for (int i = 0; i != 7; ++i)
            source[i] = null;
        GC.Collect();
        int value = 0;
        for (int i = 0; i != 7; ++i)
            value = value * 10 + (objects[i] == null ? 0 : ((Item)objects[i]).Label);
        return value;
    }

    public static int MoveLeft(int x)
    {
        var items = Destination();
        items[1].Label = x;
        Array.Copy(items, 1, items, 0, 4);
        items[3].Label = 9;
        GC.Collect();
        return Encode(items);
    }

    public static int MoveRight(int x)
    {
        var items = Destination();
        items[2].Label = x;
        Array.Copy(items, 1, items, 2, 4);
        items[2].Label = 9;
        GC.Collect();
        return Encode(items);
    }

    public static int KeepSame(int x)
    {
        var items = Destination();
        items[3].Label = x;
        Array.ConstrainedCopy(items, 1, items, 1, 4);
        GC.Collect();
        return Encode(items);
    }

    public static int ReliableLeft(int x)
    {
        var items = Destination();
        items[1].Label = x;
        Array.ConstrainedCopy(items, 1, items, 0, 4);
        items[3].Label = 9;
        GC.Collect();
        return Encode(items);
    }

    public static int ReliableRight(int x)
    {
        var items = Destination();
        items[2].Label = x;
        Array.ConstrainedCopy(items, 1, items, 2, 4);
        items[2].Label = 9;
        GC.Collect();
        return Encode(items);
    }

    public static int ExactDown(int x)
    {
        var candidates = Candidates();
        ((Item)candidates[1]).Label = x;
        var destination = Destination();
        Array.Copy(candidates, 1, destination, 2, 4);
        for (int i = 0; i < 6; ++i)
            candidates[i] = null;
        GC.Collect();
        return Encode(destination);
    }

    public static int ReliableWiden(int x)
    {
        var source = Destination();
        source[1].Label = x;
        var objects = new object[7];
        Array.ConstrainedCopy(source, 1, objects, 2, 4);
        for (int i = 0; i < 7; ++i)
            source[i] = null;
        GC.Collect();
        int result = 0;
        for (int i = 0; i != 7; ++i)
            result = result * 10 + (objects[i] == null ? 0 : ((Item)objects[i]).Label);
        return result;
    }

    public static int IncompatibleZero(int x)
    {
        var source = new Other[6];
        var target = Destination();
        target[3].Label = x;
        try { Array.Copy(source, 1, target, 2, 0); }
        catch (ArrayTypeMismatchException)
        {
            GC.Collect();
            return Encode(target);
        }
        return -106;
    }

    public static int GuaranteedOnly(int x)
    {
        var source = Candidates();
        var target = Destination();
        target[3].Label = x;
        try { Array.ConstrainedCopy(source, 1, target, 2, 4); }
        catch (ArrayTypeMismatchException)
        {
            GC.Collect();
            return Encode(target);
        }
        return -107;
    }
}
