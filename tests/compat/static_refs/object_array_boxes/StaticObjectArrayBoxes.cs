using System;

public static class StaticRefs
{
    private sealed class Node
    {
        public int Value;
    }

    private struct Part
    {
        public Node Link;
        public int Number;
    }

    private struct Record
    {
        public Part Item;
        public int[] Values;
        public string Name;
        public long Stamp;
    }

    private struct Other
    {
        public Part Item;
        public int[] Values;
        public string Name;
        public long Stamp;
    }


    private static object[] slots;
    private static object[] mirror;
    private static object direct;
    private static WeakReference probe;

    private static Record Make(int x)
    {
        var value = new Record();
        value.Item.Link = new Node { Value = x };
        value.Item.Number = unchecked(x + 7);
        value.Values = new int[1];
        value.Values[0] = ~x;
        value.Name = x < 0 ? "minus" : "plus";
        value.Stamp = ((long)x << 32) | (uint)(x ^ 17);
        return value;
    }

    private static int Digest(Record value)
    {
        return unchecked(value.Item.Link.Value * 17 + value.Item.Number * 29 + value.Values[0] * 7 +
                         value.Name.Length + (int)(value.Stamp >> 32) * 13 + (int)value.Stamp);
    }


    public static int Seed(int x)
    {
        slots = new object[3];
        var value = Make(x);
        probe = new WeakReference(value.Item.Link);
        object first = value;
        slots[0] = first;
        slots[1] = first;
        slots[2] = value;
        value.Item.Number = 0;
        GC.Collect();
        return Digest((Record)slots[0]) + (slots[1] == slots[2] ? 0 : 7);
    }

    public static int Inspect(int x)
    {
        GC.Collect();
        var fromFirst = (Record)slots[0];
        var fromSecond = (Record)slots[1];
        var fromThird = (Record)slots[2];
        return unchecked(Digest(fromFirst) * 3 + Digest(fromSecond) * 7 + Digest(fromThird) +
                         (slots[0] == slots[1] ? 17 : 0) + (slots[1] == slots[2] ? 29 : 0));
    }

    public static int Publish(int x)
    {
        direct = slots[0];
        mirror = new object[2];
        mirror[0] = direct;
        mirror[1] = slots[2];
        var copy = (Record)mirror[0];
        copy.Item.Number = 0;
        copy.Item.Link.Value = x;
        copy.Values[0] = x + 2;
        return Digest((Record)direct);
    }

    public static int Swap(int x)
    {
        slots[0] = Make(x);
        slots[1] = slots[0];
        slots[2] = slots[1];
        return slots[1] == direct ? 0 : 1;
    }

    public static int InspectMirror(int x)
    {
        GC.Collect();
        return unchecked(Digest((Record)direct) * 5 + Digest((Record)mirror[1]) +
                         (mirror[0] == direct ? 11 : 0) + (mirror[0] == mirror[1] ? 31 : 0));
    }

    public static int DirectSeed(int x)
    {
        var value = Make(x);
        probe = new WeakReference(value.Item.Link);
        direct = value;
        mirror = new object[2];
        mirror[0] = direct;
        mirror[1] = direct;
        return Digest((Record)mirror[0]);
    }

    public static int Republish(int x)
    {
        object saved = direct;
        mirror = null;
        GC.Collect();
        mirror = new object[2];
        mirror[0] = saved;
        mirror[1] = direct;
        return Digest((Record)mirror[0]);
    }

    public static int Detach(int x)
    {
        mirror = new object[2];
        GC.Collect();
        return mirror[1] == null ? 7 : 8;
    }

    public static int DropDirect(int x)
    {
        direct = null;
        GC.Collect();
        return Digest((Record)mirror[0]);
    }

    public static int Refill(int x)
    {
        var value = Make(x);
        mirror[0] = new Other { Item = value.Item, Values = value.Values, Name = value.Name, Stamp = value.Stamp };
        return Digest((Record)mirror[1]);
    }

    public static int WrongType(int x)
    {
        GC.Collect();
        try { return Digest((Record)mirror[0]); }
        catch (InvalidCastException) { return ((Other)mirror[0]).Item.Link.Value; }
    }

    public static int Last(int x)
    {
        mirror[1] = null;
        GC.Collect();
        return mirror.Length;
    }

    public static int Alive(int x)
    {
        GC.Collect();
        return probe.IsAlive ? 1 : 0;
    }

    public static int Reset(int x)
    {
        slots = null;
        mirror = null;
        direct = null;
        probe = null;
        return 0;
    }

    public static int Empty(int x)
    {
        return (slots == null ? 1 : 0) + (mirror == null ? 2 : 0) + (direct == null ? 4 : 0);
    }
}
