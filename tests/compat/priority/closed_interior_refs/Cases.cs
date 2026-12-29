using System;
using System.Runtime.CompilerServices;

internal sealed class Payload
{
    internal readonly int Value;

    internal Payload(int value) => Value = value;
}

internal struct Cell<T>
{
    internal T Data;
    internal Payload Item;
    internal Payload[] Buffer;
    internal WeakReference<Payload>[] Wrappers;
    internal WeakReference<Payload> Watch;
}

internal struct Witness
{
    internal WeakReference Alias;
    internal WeakReference<Payload> Watch;
}

public static class InteriorRoots
{
    private static void Collect()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Seed(ref Cell<int> slot, int x)
    {
        var item = new Payload(x);
        slot.Item = item;
        slot.Data = x;
        slot.Watch = new WeakReference<Payload>(item);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Alive(ref Cell<int> slot)
    {
        return slot.Watch.TryGetTarget(out var item) && item == slot.Item && item.Value == slot.Data;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Drop(ref Payload slot)
    {
        slot = null;
    }

    public static int Element(int x)
    {
        var cells = new Cell<int>[2];
        Seed(ref cells[1], x);
        Collect();
        if (!Alive(ref cells[1])) return -1;
        Drop(ref cells[1].Item);
        Collect();
        if (cells[1].Watch.TryGetTarget(out var item) || item != null) return -2;
        return x ^ 11;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void ThrowAfterStore(ref Payload slot)
    {
        slot = null;
        throw new InvalidOperationException();
    }

    public static int Unwind(int x)
    {
        var cells = new Cell<int>[1];
        Seed(ref cells[0], x);
        try
        {
            ThrowAfterStore(ref cells[0].Item);
            return -3;
        }
        catch (InvalidOperationException)
        {
            Collect();
            if (cells[0].Watch.TryGetTarget(out var old) || cells[0].Item != null) return -4;
        }
        return x ^ 13;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Cell<int>[] Make(ref Witness witness, int x)
    {
        var array = new Cell<int>[1];
        Seed(ref array[0], x);
        witness.Watch = array[0].Watch;
        return array;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Inspect(ref Payload location, ref Witness witness, int x)
    {
        Collect();
        return witness.Watch.TryGetTarget(out var value) && value == location && location.Value == x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Borrow(ref Witness witness, int x)
    {
        return Inspect(ref Make(ref witness, x)[0].Item, ref witness, x);
    }

    public static int Temporary(int x)
    {
        Witness witness = default;
        if (!Borrow(ref witness, x)) return -5;
        Collect();
        if (witness.Watch.TryGetTarget(out var old) || old != null) return -6;
        return x ^ 17;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Reset(ref object location)
    {
        location = null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Box(ref Cell<object> slot, int x)
    {
        var item = new Payload(x);
        slot.Data = item;
        slot.Watch = new WeakReference<Payload>(item);
    }

    public static int Variable(int x)
    {
        var array = new Cell<object>[1];
        Box(ref array[0], x);
        Reset(ref array[0].Data);
        Collect();
        if (array[0].Watch.TryGetTarget(out var old) || old != null) return -7;
        return x ^ 19;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Put(ref Payload[] slots, int x)
    {
        slots = new[] { new Payload(x) };
    }

    public static int Vector(int x)
    {
        var array = new Cell<int>[1];
        Put(ref array[0].Buffer, x);
        Collect();
        return array[0].Buffer[0].Value ^ 23;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void ThrowBorrow(ref Witness witness, int x)
    {
        if (!Inspect(ref Make(ref witness, x)[0].Item, ref witness, x)) return;
        throw new InvalidOperationException();
    }

    public static int UnwindTemporary(int x)
    {
        Witness witness = default;
        try
        {
            ThrowBorrow(ref witness, x);
            return -8;
        }
        catch (InvalidOperationException)
        {
            Collect();
            if (witness.Watch.TryGetTarget(out var old) || old != null) return -9;
        }
        return x ^ 29;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Replace(ref Cell<int> slot, int x)
    {
        Cell<int> next = default;
        Seed(ref next, x);
        slot = next;
        Collect();
        return x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Check(in Payload item, int x)
    {
        return item != null && item.Value == x;
    }

    public static int WholeValue(int x)
    {
        var array = new Cell<int>[2];
        Seed(ref array[1], x ^ 3);
        var first = array[1].Watch;
        ref var alias = ref array[1].Item;
        if (!Check(in alias, Replace(ref array[1], x))) return -10;
        if (first.TryGetTarget(out var prior) || prior != null) return -11;
        Drop(ref alias);
        Collect();
        if (array[1].Item != null || array[1].Watch.TryGetTarget(out _)) return -12;
        return x ^ 31;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Rename(ref string slot)
    {
        slot = "changed";
    }

    public static int Text(int x)
    {
        var cells = new Cell<string>[2];
        cells[0].Data = "original";
        cells[1].Data = cells[0].Data;
        Rename(ref cells[1].Data);
        if (cells[0].Data != "original" || cells[1].Data != "changed") return -13;
        return x ^ 37;
    }

    public static int Bounds(int x)
    {
        var array = new Cell<int>[1];
        Seed(ref array[0], x);
        try
        {
            Drop(ref array[1].Item);
            return -14;
        }
        catch (IndexOutOfRangeException)
        {
            Collect();
            if (!Alive(ref array[0])) return -15;
        }
        return x ^ 41;
    }

    public static int Choice(int x)
    {
        var cells = new Cell<int>[2];
        Seed(ref cells[0], x);
        Seed(ref cells[1], x ^ 7);
        ref var alias = ref ((x & 1) == 0 ? ref cells[0].Item : ref cells[1].Item);
        Drop(ref alias);
        Collect();
        if (cells[x & 1].Watch.TryGetTarget(out _)) return -16;
        if (!Alive(ref cells[1 - (x & 1)])) return -17;
        return x ^ 43;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Populate(ref Cell<int> cell, int x)
    {
        Put(ref cell.Buffer, x);
        cell.Watch = new WeakReference<Payload>(cell.Buffer[0]);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Remove(ref Payload[] items)
    {
        items = null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool VectorLive(ref Cell<int> cell, int x)
    {
        return cell.Watch.TryGetTarget(out var item) && item == cell.Buffer[0] && item.Value == x;
    }

    public static int Young(int x)
    {
        var cells = new Cell<int>[2];
        Collect();
        Collect();
        Populate(ref cells[1], x);
        GC.Collect(0);
        if (!VectorLive(ref cells[1], x)) return -18;
        Remove(ref cells[1].Buffer);
        Collect();
        if (cells[1].Watch.TryGetTarget(out var old) || old != null) return -19;
        return x ^ 47;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void ClearGeneric<T>(ref Cell<T> value)
    {
        Drop(ref value.Item);
    }

    public static int GenericMethod(int x)
    {
        var cells = new Cell<int>[1];
        Seed(ref cells[0], x);
        ClearGeneric(ref cells[0]);
        Collect();
        if (cells[0].Watch.TryGetTarget(out _)) return -20;
        return x ^ 53;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Install(ref WeakReference<Payload>[] items, ref Witness witness, int x)
    {
        var wrapper = new WeakReference<Payload>(new Payload(x));
        items = new[] { wrapper };
        witness.Alias = new WeakReference(wrapper);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Empty(in WeakReference<Payload>[] items, ref Witness witness)
    {
        return items[0] != null && items[0] == witness.Alias.Target &&
            !items[0].TryGetTarget(out var old) && old == null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Release(ref WeakReference<Payload>[] items)
    {
        items = null;
    }

    public static int Wrapper(int x)
    {
        var cells = new Cell<int>[1];
        Witness witness = default;
        Install(ref cells[0].Wrappers, ref witness, x);
        Collect();
        if (!Empty(in cells[0].Wrappers, ref witness)) return -21;
        Release(ref cells[0].Wrappers);
        Collect();
        if (witness.Alias.IsAlive) return -22;
        return x ^ 59;
    }
}
