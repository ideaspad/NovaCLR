extern alias Twin;

using System;
using Shared;
using Other = Twin::Shared;

public static class NestedFields
{
    private static Cell<int> Replace(Cell<Cell<int>> slot, Cell<int> replacement)
    {
        Cell<int> previous = slot.Value;
        slot.Value = replacement;
        return previous;
    }

    public static int Control(int x) => x ^ 17;

    public static int Simple(int x)
    {
        var cell = new Cell<int>(x);
        cell.Write(x + 3);
        return cell.Value - cell.Read() + x;
    }

    public static int Direct(int x)
    {
        var box = new Cell<Cell<int>>(new Cell<int>(x));
        box.Value.Value += 7;
        GC.Collect();
        return box.Value.Value;
    }

    public static int Methods(int x)
    {
        var old = new Cell<int>(x);
        var box = new Cell<Cell<int>>(old);
        var next = new Cell<int>(~x);
        box.Write(next);
        GC.Collect();
        box.Read().Write(x + 5);
        return box.Read() == next ? next.Read() + old.Read() : -111;
    }

    public static int ReplaceField(int x)
    {
        var box = new Cell<Cell<int>>(new Cell<int>(x));
        var previous = Replace(box, new Cell<int>(x + 13));
        previous.Write(x * 5);
        GC.Collect();
        return previous.Value ^ box.Read().Read();
    }

    public static int Exchange(int x)
    {
        var box = new Frame<Cell<string>>(new Cell<string>("first"));
        var previous = box.Exchange(new Cell<string>("second"));
        GC.Collect();
        return x + previous.Read().Length * 11 + box.Current.Value.Length;
    }

    public static int Identity(int x)
    {
        object box = new Cell<Cell<int>>(new Cell<int>(x));
        if (box is Cell<Cell<string>> || box is Cell<Cell<object>> ||
            box is Cell<Frame<int>> || box is Frame<Cell<int>> ||
            box is Other.Cell<Other.Cell<int>>) return -97;
        var slot = box as Cell<Cell<int>>;
        return slot == null ? -93 : slot.Value.Read() + 31;
    }

    public static int MixedParameters(int x)
    {
        var cell = new Cell<int>(x);
        var wrap = new Cell<Cell<int>>(cell);
        var next = new Cell<int>(x + 9);
        var selected = wrap.Choose(x, next);
        var before = wrap.Assign(cell, next);
        return before.Read() ^ selected.Read() ^ wrap.Read().Read();
    }

    public static int NullFlow(int x)
    {
        var box = new Cell<Cell<object>>(new Cell<object>("text"));
        var first = box.Read();
        box.Write(null);
        GC.Collect();
        if (box.Value != null) return -119;
        box.Value = first;
        return x + ((string)box.Read().Value).Length;
    }

    public static int Vector(int x)
    {
        var box = new Cell<Cell<int[]>>(new Cell<int[]>(new[] { x, 5 }));
        box.Value.Read()[0] ^= 13;
        GC.Collect();
        return box.Read().Value[0] + box.Value.Value[1];
    }

    public static int TwinCast(int x)
    {
        object box = new Other.Cell<Other.Cell<int>>(new Other.Cell<int>(x));
        try
        {
            _ = (Cell<Cell<int>>)box;
            return -121;
        }
        catch (InvalidCastException)
        {
            var original = (Other.Cell<Other.Cell<int>>)box;
            return original.Read().Value ^ 41;
        }
    }

    public static int ReferenceChange(int x)
    {
        var slot = new Cell<Cell<object>>(new Cell<object>("old"));
        var value = slot.Read();
        value.Stamp = x + 11;
        var marker = new Cell<int>(x);
        value.Write(marker);
        GC.Collect();
        if (value.Value != marker) return -131;
        value.Value = "next";
        GC.Collect();
        int length = ((string)value.Read()).Length;
        value.Write(null);
        return value.Read() == null ? value.Stamp ^ length : -135;
    }

    public static int TextVectors(int x)
    {
        var text = new Cell<Cell<string[]>>(new Cell<string[]>(new[] { "foo", "bar" }));
        var items = new Cell<Cell<object[]>>(new Cell<object[]>(new object[] { text }));
        GC.Collect();
        if (items.Read().Value[0] != text) return -139;
        text.Read().Value[0] = "changed";
        return x - text.Value.Read()[0].Length;
    }

    private static object _saved;

    public static int Save(int x)
    {
        _saved = new Cell<Cell<int>>(new Cell<int>(x));
        return _saved is Cell<Cell<int>> ? x - 37 : -125;
    }

    public static int Restore(int x)
    {
        GC.Collect();
        var box = (Cell<Cell<int>>)_saved;
        var previous = Replace(box, new Cell<int>(x));
        return previous.Read() - box.Value.Read();
    }

    public static void Main()
    {
        foreach (var test in new Func<int, int>[] {
            Control, Simple, Direct, Methods, ReplaceField, Exchange, Identity,
            MixedParameters, NullFlow, Vector, TwinCast, ReferenceChange, TextVectors, Save, Restore
        })
        {
            Console.Write("NestedFields\t" + test.Method.Name);
            foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(x));
            Console.WriteLine();
        }
    }
}
