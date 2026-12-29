using System;
using System.Collections.Generic;

public static class Entry
{
    private class Ancestor
    {
        public List<int> Data;
        public int Tag;
        public List<int> Tail;
        public List<int> Expose() => Data;
        public virtual int Read() => Data.Count + Tag;
        public bool Match(int x)
        {
            GC.Collect(0);
            return x == Data[0];
        }
    }

    private class Middle : Ancestor
    {
        public readonly List<int> Keep;
        public Middle() { Keep = new List<int> { 7 }; }
        public Middle Copy() => (Middle)MemberwiseClone();
        public override int Read() => Keep[0] + base.Read();
    }

    private sealed class Leaf : Middle
    {
        public new List<int> Data;
        public int Offset;
        public List<int> Link { get; set; }
    }

    private static Leaf saved;
    private static Middle clone;
    private static Ancestor escaped;

    private static bool Throw(int x)
    {
        if (x == 4) throw new InvalidOperationException();
        return x == 2;
    }

    public static int Hidden(int x)
    {
        if (saved == null)
        {
            saved = new Leaf { Data = new List<int> { 8 }, Tag = 10, Offset = 30 };
            Ancestor root = saved;
            root.Data = new List<int> { 9, 11 };
            root.Tail = root.Data;
        }
        GC.Collect();
        Ancestor a = saved;
        saved.Data.Add(x);
        a.Data.Add(8);
        if (a.Data == saved.Data || a.Tail != a.Data) return -91;
        return a.Tail.Count * 1000 + saved.Data.Count * 10 + a.Tag + saved.Data[0] + a.Data[0] + saved.Offset;
    }

    public static int Alias(int x)
    {
        var leaf = new Leaf { Data = new List<int> { 1 } };
        Ancestor owner = leaf;
        owner.Data = leaf.Data;
        owner.Tail = owner.Data;
        owner.Data = null;
        leaf.Data = null;
        GC.Collect();
        owner.Tail.Add(x);
        return owner.Tail[1] + leaf.Keep[0];
    }

    public static int Clone(int x)
    {
        if (clone == null)
        {
            var item = new Middle { Data = new List<int> { 61, x } };
            item.Tail = item.Data;
            clone = item.Copy();
            item.Data = null;
        }
        GC.Collect();
        clone.Data.Add(x);
        return clone.Tail.Count + clone.Data[0] + clone.Keep[0];
    }

    public static int Property(int x)
    {
        var item = new Leaf { Link = new List<int> { x, 19 } };
        item.Data = item.Link;
        GC.Collect();
        item.Link.Add(22);
        return item.Link == item.Data ? item.Data[2] : -92;
    }

    public static int Virtual(int x)
    {
        Ancestor owner = new Leaf { Tag = x };
        owner.Data = new List<int> { 3 };
        owner.Tail = owner.Expose();
        GC.Collect();
        owner.Tail.Add(x);
        return owner.Read();
    }

    public static int Predicate(int x)
    {
        Ancestor owner = new Leaf();
        owner.Data = new List<int> { 5, x };
        return owner.Data.FindIndex(new Predicate<int>(owner.Match));
    }

    public static int Identity(int x)
    {
        Ancestor owner = new Leaf();
        var list = new List<int> { 3 };
        owner.Data = list;
        owner.Tail = owner.Data;
        GC.Collect();
        if (!ReferenceEquals(owner.Data, owner.Tail)) return -93;
        owner.Tail = null;
        return ReferenceEquals(list, owner.Data) ? x + 15 : -94;
    }

    public static int Fault(int x)
    {
        escaped = new Leaf();
        escaped.Data = new List<int> { 2, 3, 4, x };
        escaped.Tail = escaped.Data;
        try { return escaped.Data.RemoveAll(new Predicate<int>(Throw)); }
        finally { escaped.Data = null; GC.Collect(); }
    }

    public static int Recover(int x)
    {
        var other = new List<int> { 7, 9 };
        GC.Collect(1);
        var alias = escaped.Tail;
        escaped.Tail = null;
        GC.Collect();
        alias.Add(x);
        escaped.Tail = alias;
        return alias[0] * 10000 + alias[1] * 1000 + alias[2] * 100 + other[1] + alias.Count;
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] input = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int, int>[] { Hidden, Alias, Clone, Property, Virtual, Predicate, Identity, Fault, Recover })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(input, x =>
            {
                try { return run(x); }
                catch (InvalidOperationException) when (run == Fault) { return 0; }
            })));
    }
}
