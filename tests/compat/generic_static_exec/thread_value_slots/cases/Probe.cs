using System;

public sealed class Cell
{
    public int Value;
    public Cell Next;
}

public struct Part
{
    public int Count;
    public Cell Owner;
    public Cell[] Edges;
    public int[] Data;
    public string Text;
}

public struct Packet
{
    public long Wide;
    public Part Item;
}

public struct Tagged<T>
{
    public T Mark;
    public Part Item;
    public Cell Alias;
}

public struct Tally
{
    public long Stamp;
    public int Runs;
}

public struct Erased
{
    public object Hidden;
}

public static class Box<TTag, T>
{
    [ThreadStatic] public static T Value;
    public static T Shared;
}

public static class Frame<T>
{
    [ThreadStatic] public static Packet Direct;
    [ThreadStatic] public static Tagged<T> Tag;
    public static readonly int First;

    static Frame()
    {
        Direct = Probe.Build(++Probe.Starts);
        First = Inspect();
        Direct.Item.Count += 4;
    }

    public static int Inspect() => Probe.Score(Direct);
}

public static class Probe
{
    internal static int Starts;

    internal static Packet Build(int x)
    {
        Packet result = default;
        result.Wide = ((long)x << 32) | 0xffffffffL;
        result.Item.Count = x;
        result.Item.Owner = new Cell { Value = x };
        result.Item.Owner.Next = result.Item.Owner;
        result.Item.Edges = new Cell[] { result.Item.Owner };
        result.Item.Data = new int[1];
        result.Item.Data[0] = x;
        result.Item.Text = "ab";
        return result;
    }

    internal static int Score(Packet value)
    {
        GC.Collect();
        if (value.Item.Owner == null)
            return value.Wide == 0 && value.Item.Count == 0 && value.Item.Data == null &&
                value.Item.Edges == null && value.Item.Text == null ? -1 : -9;
        if ((int)value.Wide != -1 || value.Item.Edges[0] != value.Item.Owner) return -8;
        return (int)(value.Wide >> 32) * 10000 + value.Item.Count * 1000 +
            value.Item.Owner.Next.Value * 100 + value.Item.Data[0] * 10 + value.Item.Text.Length;
    }

    public static int First(int x) => Frame<int>.First;
    public static int Second(int x) => Frame<string>.First;
    public static int Direct(int x) => Frame<int>.Inspect();
    public static int Other(int x) => Frame<string>.Inspect();
    public static int Count(int x) => Starts;
    public static int Read(int x) => Score(Box<int, Packet>.Value);
    public static int CopyValue(int x) => Score(Box<long, Packet>.Value);
    public static int Published(int x) => Score(Box<int, Packet>.Shared);

    public static int Install(int x)
    {
        var value = Build(x);
        Box<int, Packet>.Value = value;
        value.Item.Count += 50;
        value.Item.Owner.Value++;
        value.Item.Data[0] += 2;
        value.Item = default;
        return Read(x);
    }

    public static int Copy(int x)
    {
        Box<long, Packet>.Value = Box<int, Packet>.Value;
        Box<long, Packet>.Value.Item.Count += x;
        Box<long, Packet>.Value.Item.Owner.Value += 2;
        return CopyValue(x);
    }

    private static int Overwrite(ref int count, int x)
    {
        Box<int, Packet>.Value = Build(x);
        GC.Collect();
        count += 5;
        return Read(x);
    }

    public static int Alias(int x) => Overwrite(ref Box<int, Packet>.Value.Item.Count, x);

    private static int Replace(ref Cell owner, int x)
    {
        Box<int, Packet>.Value = Build(x);
        GC.Collect();
        var next = new Cell { Value = x + 3 };
        next.Next = next;
        owner = next;
        Box<int, Packet>.Value.Item.Edges[0] = owner;
        GC.Collect();
        return Read(x);
    }

    public static int RefAlias(int x) => Replace(ref Box<int, Packet>.Value.Item.Owner, x);

    public static int ClearPart(int x)
    {
        Box<int, Packet>.Value.Item = default;
        GC.Collect();
        var value = Box<int, Packet>.Value;
        return value.Item.Owner == null && value.Item.Data == null &&
            value.Item.Edges == null && value.Item.Text == null &&
            value.Item.Count == 0 ? (int)(value.Wide >> 32) : -1;
    }

    public static int Clear(int x)
    {
        Box<int, Packet>.Value = default;
        return Read(x);
    }

    public static int Publish(int x)
    {
        Box<int, Packet>.Shared = Box<int, Packet>.Value;
        Box<int, Packet>.Value = default;
        return Published(x);
    }

    public static int Import(int x)
    {
        Box<int, Packet>.Value = Box<int, Packet>.Shared;
        Box<int, Packet>.Shared = default;
        return Read(x);
    }

    public static int Change(int x)
    {
        Box<int, Packet>.Shared.Item.Count += x;
        Box<int, Packet>.Shared.Item.Owner.Value += 1;
        return Published(x);
    }

    public static int InstallTag(int x)
    {
        var source = Build(x);
        var value = new Tagged<int> { Mark = x, Item = source.Item, Alias = source.Item.Owner };
        Frame<int>.Tag = value;
        Box<long, Tagged<int>>.Value = Frame<int>.Tag;
        Frame<int>.Tag = default;
        return ReadTag(x);
    }

    public static int ReadTag(int x)
    {
        GC.Collect();
        var value = Box<long, Tagged<int>>.Value;
        return value.Alias == null ? -1 : value.Mark + value.Alias.Next.Value + value.Item.Edges[0].Value +
            value.Item.Count + value.Item.Data[0] + value.Item.Text.Length;
    }

    public static int StoreTally(int x)
    {
        var local = new Tally { Stamp = (long)x << 33, Runs = x };
        Box<long, Tally>.Value = local;
        Box<long, Tally>.Value.Runs += x;
        return ReadTally(x);
    }

    public static int ReadTally(int x)
    {
        var local = Box<long, Tally>.Value;
        return (int)(local.Stamp >> 33) * 100 + local.Runs;
    }

    public static int Fault(int x)
    {
        Box<int, Packet>.Value = Build(x);
        return 42 / (x - 9);
    }

    public static int Reset(int x)
    {
        Box<int, Packet>.Value = default;
        Box<long, Packet>.Value = default;
        Box<long, Tagged<int>>.Value = default;
        Frame<int>.Direct = default;
        Frame<string>.Direct = default;
        return Starts;
    }

    public static int LiveBytes(int x)
    {
        GC.Collect();
        return (int)GC.GetTotalMemory(false);
    }

    // An erased field can hold an invocation-local box. Reject this plan
    // even though no instruction accesses Hidden directly.
    public static int Unsupported(int x)
    {
        Starts = x;
        Box<int, Erased>.Value = default;
        return x;
    }
}
