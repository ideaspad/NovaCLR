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

    private static Record[] records;
    private static Record[] alias;
    private static object box;
    private static object otherBox;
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

    public static int Empty(int x)
    {
        return (records == null ? 1 : 0) + (alias == null ? 2 : 0) +
               (box == null ? 4 : 0) + (otherBox == null ? 8 : 0);
    }

    public static int PutArray(int x)
    {
        records = new Record[2];
        records[1] = Make(x);
        probe = new WeakReference(records[1].Item.Link);
        alias = records;
        GC.Collect();
        return Digest(alias[1]);
    }

    public static int ReplaceArray(int x)
    {
        records = new Record[1];
        records[0] = Make(x);
        return records == alias ? 0 : 1;
    }

    public static int EditArray(int x)
    {
        alias[1].Item.Number = x;
        alias[1].Values[0] = unchecked(x + 3);
        return unchecked(Digest(alias[1]) + (alias == records ? 31 : 0));
    }

    public static int ReadArray(int x)
    {
        GC.Collect();
        return unchecked(x + Digest(records[records.Length - 1]) * 37 + Digest(alias[1]));
    }

    public static int ClearArray(int x)
    {
        alias = null;
        return records.Length;
    }

    public static int PutBox(int x)
    {
        var value = Make(x);
        probe = new WeakReference(value.Item.Link);
        box = value;
        otherBox = box;
        value.Item.Number = 0;
        GC.Collect();
        return Digest((Record)box);
    }

    public static int ReadBox(int x)
    {
        GC.Collect();
        var copy = (Record)otherBox;
        copy.Item.Number = 0;
        copy.Item.Link.Value = x;
        return unchecked(Digest((Record)box) * 13 + Digest((Record)otherBox) + (box == otherBox ? 43 : 0));
    }

    public static int ReplaceBox(int x)
    {
        box = Make(x);
        return box == otherBox ? 0 : 1;
    }

    public static int WrongBox(int x)
    {
        var value = Make(x);
        box = new Other { Item = value.Item, Values = value.Values, Name = value.Name, Stamp = value.Stamp };
        try { return Digest((Record)box); }
        catch (InvalidCastException) { return 71; }
    }

    public static int ReadOther(int x)
    {
        var value = (Other)box;
        return unchecked(value.Item.Number + value.Values[0] + value.Name.Length +
                         (int)value.Stamp + value.Item.Link.Value * 47);
    }

    public static int ClearBox(int x)
    {
        otherBox = null;
        box = x;
        return (int)box;
    }

    public static int Alive(int x)
    {
        GC.Collect();
        return probe.IsAlive ? 1 : 0;
    }

    public static int Reset(int x)
    {
        records = null;
        alias = null;
        box = null;
        otherBox = null;
        probe = null;
        return Empty(x);
    }
}
