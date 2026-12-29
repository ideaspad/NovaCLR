public sealed class Cell
{
    public int Value;

    public Cell() : this(7) { }
    public Cell(int value) => Value = value;
    public int Read() => Value;
    public void Set(int value) => Value = value;
    public int Constant() => 91;
}

public class Envelope
{
    public int Tag;
    public Cell Link;

    public Envelope(int tag) => Tag = tag;
}

public abstract class NativeBase
{
    public nint Value;
    public readonly nint Seed;

    protected NativeBase(int x)
    {
        Seed = unchecked((nint)0x1234567800000000L) ^ x;
        Value = Seed;
    }
}

public sealed class NativeCell : NativeBase
{
    public new nuint Value;

    public NativeCell(int x) : this(x, 17) { }
    private NativeCell(int x, int tag) : base(x)
        => Value = unchecked((nuint)0xfedcba9800000000UL) ^ (uint)(x + tag);
}

public class NativeLayer : NativeBase
{
    public new nuint Value;

    protected NativeLayer(int x) : base(x)
    {
        Value = unchecked((nuint)Seed + 0x41U);
        base.Value ^= x;
    }
}

public sealed class NativeLeaf : NativeLayer
{
    public readonly nuint Snapshot;

    public NativeLeaf(int x) : this(x, 5)
    {
        Value = unchecked(Value + 11U);
    }

    private NativeLeaf(int x, int delta) : base(x)
    {
        Snapshot = Value;
        Value = unchecked(Value * (nuint)delta);
    }
}

public static class InstanceCases
{
    private static void Update(ref nint value, ref nuint other)
    {
        value ^= unchecked((nint)0x0000ff000000007fL);
        other += unchecked((nuint)0x0000000100000003UL);
    }

    public static int Inherited(int x)
    {
        var cell = new NativeCell(x);
        NativeBase parent = cell;
        Update(ref parent.Value, ref cell.Value);
        return unchecked((int)(parent.Value ^ (parent.Value >> 17)) +
            3 * (int)(cell.Value ^ (cell.Value >> 13)) + 7 * (int)(parent.Seed >> 11));
    }

    public static int ConstructorOrder(int x)
    {
        var leaf = new NativeLeaf(x);
        NativeBase root = leaf;
        return unchecked((int)leaf.Snapshot + 3 * (int)leaf.Value +
            7 * (int)(leaf.Value >> 19) + 13 * (int)(root.Value >> 23) + (int)root.Seed);
    }

    public static int SeparateReceivers(int x)
    {
        var first = new NativeLeaf(x);
        var second = new NativeLeaf(~x);
        NativeBase left = first;
        NativeBase right = second;
        Update(ref left.Value, ref second.Value);
        return unchecked((int)(left.Value >> 21) + 3 * (int)(right.Value >> 21) +
            7 * (int)(first.Value >> 17) + 11 * (int)(second.Value >> 17) +
            (int)first.Value - (int)second.Value);
    }

    public static int NullAddress(int x)
    {
        NativeCell cell = x == 0 ? null : new NativeCell(x);
        NativeBase parent = cell;
        Update(ref parent.Value, ref cell.Value);
        return (int)cell.Value;
    }

    public static int Construct(int x) => new Cell(x).Value;
    public static int Chained(int x) => unchecked(new Cell().Value + x);

    public static int DefaultLink(int x)
    {
        var holder = new Envelope(x);
        return holder.Link == null ? holder.Tag : -1;
    }

    public static int Alias(int x)
    {
        var holder = new Envelope(3);
        var cell = new Cell(1);
        holder.Link = cell;
        cell.Set(x);
        return unchecked(holder.Link.Read() + holder.Tag);
    }

    public static void Write(Envelope holder, int x)
    {
        holder.Link = new Cell(x);
        holder.Tag = 11;
    }

    public static int StaticWrite(int x)
    {
        var holder = new Envelope(0);
        Write(holder, x);
        return unchecked(holder.Link.Value - holder.Tag);
    }

    public static int Guard(int x)
    {
        Cell cell = x < 0 ? null : new Cell(x);
        if (cell == null)
            return -5;
        return cell.Read();
    }

    public static int NullLoad(int x)
    {
        Cell cell = x == 0 ? null : new Cell(x);
        return cell.Value;
    }

    public static int NullStore(int x)
    {
        Cell cell = x == 0 ? null : new Cell(0);
        cell.Value = x;
        return cell.Value;
    }

    public static int NullCall(int x)
    {
        Cell cell = x == 0 ? null : new Cell(x);
        return cell.Constant();
    }
}
