using System;

public static class StaticRefs
{
    private sealed class Node
    {
        public int Value;
    }

    private struct Cell
    {
        public Node Link;
        public int Number;
        public long Stamp;
    }

    private struct Other
    {
        public Node Link;
        public int Number;
        public long Stamp;
    }

    private struct Temporary
    {
        public object Link;
        public int Number;
        public long Stamp;
    }

    private static object[] slots;
    private static object[] mirror;
    private static object direct;
    private static Cell[] destination;
    private static WeakReference weak;

    private static Cell Make(int x)
    {
        return new Cell { Link = new Node { Value = ~x }, Number = x, Stamp = ((long)x << 32) | (uint)(x ^ 7) };
    }

    private static int Digest(Cell cell)
    {
        return unchecked(cell.Number * 17 + cell.Link.Value * 13 + (int)(cell.Stamp >> 32) * 5 + (int)cell.Stamp);
    }

    public static int Seed(int x)
    {
        var values = new Cell[3];
        values[0] = Make(x);
        values[1] = Make(x + 1);
        values[2] = Make(x + 2);
        weak = new WeakReference(values[0].Link);
        slots = new object[4];
        Array.Copy(values, 0, slots, 1, 3);
        return Digest((Cell)slots[1]);
    }

    public static int Clone(int x)
    {
        mirror = new object[3];
        Array.Copy(slots, 1, mirror, 0, 3);
        direct = mirror[0];
        return slots[1] == direct ? 17 : 0;
    }

    public static int Alias(int x)
    {
        GC.Collect();
        var copy = (Cell)slots[1];
        copy.Number = 0;
        copy.Link.Value = x;
        return unchecked(Digest((Cell)direct) + Digest((Cell)mirror[0]) * 3 +
                         (direct == slots[1] && direct == mirror[0] ? 41 : 0));
    }

    public static int Partial(int x)
    {
        var value = Make(x);
        destination = new Cell[3];
        destination[0] = Make(x + 1);
        destination[1] = Make(x + 2);
        destination[2] = Make(x + 3);
        slots[2] = new Other { Link = value.Link, Number = value.Number, Stamp = value.Stamp };
        Array.Copy(slots, 1, destination, 0, 3);
        return 0;
    }

    public static int Prefix(int x)
    {
        GC.Collect();
        return unchecked(Digest(destination[0]) * 17 + Digest(destination[1]) * 3 + Digest(destination[2]));
    }

    public static int Alive(int x)
    {
        GC.Collect();
        return weak.IsAlive ? 1 : 0;
    }

    public static int Clear(int x)
    {
        slots = null;
        direct = null;
        mirror = null;
        destination = null;
        GC.Collect();
        return 31;
    }

    public static int Read(int x)
    {
        GC.Collect();
        return Digest((Cell)slots[1]);
    }

    public static int Bad(int x)
    {
        var values = new Temporary[2];
        values[0] = new Temporary { Link = new Node { Value = x }, Number = x, Stamp = x };
        values[1] = values[0];
        Array.Copy(values, 0, slots, 1, 2);
        return 33;
    }


    private struct Pad
    {
        public Node Reference;
    }

    private static Pad[] padding;

    public static int Reserve(int x)
    {
        padding = new Pad[699000];
        padding[0].Reference = new Node { Value = x };
        return padding[0].Reference.Value;
    }

    public static int Release(int x)
    {
        padding = null;
        return slots.Length;
    }

    public static int DropAliases(int x)
    {
        direct = null;
        mirror = null;
        return slots.Length;
    }

    public static int Replace(int x)
    {
        var values = new Cell[2];
        values[0] = Make(x);
        values[1] = Make(x + 1);
        Array.Copy(values, 0, slots, 1, 2);
        return Digest((Cell)slots[1]);
    }

    public static int MoveTemporary(int x)
    {
        var values = new object[2];
        values[0] = new Temporary { Link = new Node { Value = x }, Number = x, Stamp = x };
        values[1] = values[0];
        Array.Copy(values, 0, slots, 1, 2);
        return 91;
    }

    public static int MoveExisting(int x)
    {
        var values = new object[2];
        values[0] = Make(x);
        values[1] = values[0];
        Array.Copy(values, 0, slots, 1, 2);
        return slots[1] == slots[2] ? 67 : 0;
    }

    public static int CheckExisting(int x)
    {
        GC.Collect();
        return unchecked(Digest((Cell)slots[1]) + (slots[1] == slots[2] ? 67 : 0));
    }

    public static int Shift(int x)
    {
        Array.Copy(slots, 1, slots, 0, 3);
        return unchecked(Digest((Cell)slots[0]) + (slots[2] == slots[3] ? 43 : 0));
    }

    public static int Detached(int x)
    {
        object[] saved = slots;
        slots = new object[4];
        var values = new Cell[1];
        values[0] = Make(x);
        Array.Copy(values, 0, slots, 1, 1);
        GC.Collect();
        mirror = saved;
        return Digest((Cell)mirror[1]);
    }

    public static int ReadDetached(int x)
    {
        GC.Collect();
        return unchecked(Digest((Cell)mirror[1]) * 5 + Digest((Cell)slots[1]));
    }

    public static int Reliable(int x)
    {
        var values = new Temporary[1];
        values[0] = new Temporary { Link = new Node { Value = x }, Number = x, Stamp = x };
        try { Array.ConstrainedCopy(values, 0, slots, 1, 1); }
        catch (ArrayTypeMismatchException) { return 87; }
        return -1;
    }
}
