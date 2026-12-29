using System;
using System.Runtime.CompilerServices;

internal sealed class Payload
{
    internal readonly int Value;
    internal Payload(int value) => Value = value;
}

internal struct Cell
{
    internal int Tag;
    internal Payload Item;
}

internal struct Packet
{
    internal Cell Leaf;
    internal WeakReference<Payload> Watch;
}

internal struct Witness
{
    internal WeakReference<Payload> Watch;
}

internal struct Node<T>
{
    internal T Field;
    internal Payload Next;
}

public static class OptionalRoots
{
    private static void Collect()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Cell Make(int x)
    {
        Cell c;
        c.Tag = x;
        c.Item = new Payload(x);
        return c;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object Lift(Cell? cell) => cell;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Cell? Read(object cell) => (Cell?)cell;

    public static int Control(int x)
    {
        object box = Make(x);
        return ((Cell)box).Item.Value ^ 7;
    }

    public static int Empty(int x)
    {
        Cell? cell = default;
        return (object)cell == null ? x ^ 11 : -1;
    }

    public static int Copy(int x)
    {
        object item = Make(x);
        Cell? cell = (Cell?)item;
        object box = cell;
        return ((Cell)box).Item.Value ^ 13;
    }

    public static int Call(int x)
    {
        return ((Cell)Lift(Read(Make(x)))).Item.Value ^ 17;
    }

    public static int Wrong(int x)
    {
        try { Read(x); }
        catch (InvalidCastException) { return x ^ 19; }
        return -1;
    }

    public static int Zero(int x)
    {
        object item = default(Cell);
        object again = Lift(Read(item));
        return again is Cell && !ReferenceEquals(item, again) && ((Cell)again).Item == null ? x ^ 23 : -2;
    }

    public static int Closed(int x)
    {
        Node<int> c;
        c.Field = x;
        c.Next = new Payload(x);
        object boxed = c;
        Node<int>? value = (Node<int>?)boxed;
        return ((Node<int>)(object)value).Next.Value ^ 29;
    }

    public static int Incompatible(int x)
    {
        Node<int> c;
        c.Field = x;
        c.Next = new Payload(x);
        object boxed = c;
        try
        {
            Node<uint>? bad = (Node<uint>?)boxed;
            return (object)bad == null ? -3 : -4;
        }
        catch (InvalidCastException) { return x ^ 31; }
    }

    public static int TypeTest(int x)
    {
        object item = Make(x);
        object other = x;
        Cell? a = item as Cell?;
        Cell? b = other as Cell?;
        if (Lift(b) != null || Lift(Read(null)) != null) return -5;
        return ((Cell)Lift(a)).Item.Value ^ 37;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Cell? Seed(ref Witness witness, int x)
    {
        Cell value = Make(x);
        witness.Watch = new WeakReference<Payload>(value.Item);
        return (Cell?)(object)value;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Inspect(Cell? slot, ref Witness witness, int x)
    {
        var cell = (Cell)(object)slot;
        return witness.Watch.TryGetTarget(out var item) && item == cell.Item && item.Value == x && cell.Tag == x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Released(ref Witness witness)
    {
        Collect();
        return !witness.Watch.TryGetTarget(out var item) && item == null;
    }

    // Avoid a tier-zero spill keeping the old return buffer alive after the
    // explicit reset. Lift(value) observes that the local is empty as well.
    [MethodImpl(MethodImplOptions.NoInlining | MethodImplOptions.AggressiveOptimization)]
    public static int Local(int x)
    {
        Witness witness = default;
        Cell? value = Seed(ref witness, x);
        Collect();
        if (!Inspect(value, ref witness, x)) return -6;
        value = default;
        if (!Released(ref witness) || Lift(value) != null) return -7;
        return x ^ 41;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Keep(Cell? slot, ref Witness witness, int x)
    {
        Collect();
        return Inspect(slot, ref witness, x);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Pass(ref Witness witness, int x) => Keep(Seed(ref witness, x), ref witness, x);

    public static int Argument(int x)
    {
        Witness witness = default;
        if (!Pass(ref witness, x)) return -8;
        return Released(ref witness) ? x ^ 43 : -9;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Interrupt(int x)
    {
        Collect();
        return x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Suspend(ref Witness witness, int x) =>
        Inspect(Seed(ref witness, x), ref witness, Interrupt(x));

    public static int Stack(int x)
    {
        Witness witness = default;
        if (!Suspend(ref witness, x)) return -10;
        return Released(ref witness) ? x ^ 47 : -11;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Duplicate(ref Witness witness, int x)
    {
        Cell? original = Seed(ref witness, x);
        Cell? copy = original;
        original = default;
        Collect();
        return Lift(original) == null && Inspect(copy, ref witness, x);
    }

    public static int Copied(int x)
    {
        Witness witness = default;
        if (!Duplicate(ref witness, x)) return -12;
        return Released(ref witness) ? x ^ 53 : -13;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Boxed(ref Witness witness, int x)
    {
        object box = Lift(Seed(ref witness, x));
        Collect();
        return Inspect(Read(box), ref witness, x);
    }

    public static int BoxRoot(int x)
    {
        Witness witness = default;
        if (!Boxed(ref witness, x)) return -14;
        return Released(ref witness) ? x ^ 59 : -15;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static T? ReadAs<T>(object item) where T : struct => (T?)item;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object LiftAs<T>(T? item) where T : struct => item;

    public static int Generic(int x)
    {
        object first = Make(x);
        Cell? lifted = ReadAs<Cell>(first);
        object boxed = LiftAs(lifted);
        if (ReferenceEquals(first, boxed) || LiftAs(ReadAs<Cell>(null)) != null) return -16;
        return ((Cell)boxed).Item.Value ^ 61;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Node<int>? SeedClosed(ref Witness witness, int x)
    {
        Node<int> c;
        c.Field = x;
        c.Next = new Payload(x);
        witness.Watch = new WeakReference<Payload>(c.Next);
        return (Node<int>?)(object)c;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool InspectClosed(Node<int>? value, ref Witness witness, int x)
    {
        Collect();
        Node<int> c = (Node<int>)(object)value;
        return witness.Watch.TryGetTarget(out var item) && item == c.Next && c.Field == x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool PassClosed(ref Witness witness, int x) =>
        InspectClosed(SeedClosed(ref witness, x), ref witness, x);

    public static int ClosedRoot(int x)
    {
        Witness witness = default;
        if (!PassClosed(ref witness, x)) return -17;
        return Released(ref witness) ? x ^ 67 : -18;
    }

    public static int ClosedMethod(int x)
    {
        Node<int> c;
        c.Next = new Payload(x);
        c.Field = x;
        object first = c;
        object boxed = LiftAs(ReadAs<Node<int>>(first));
        return ((Node<int>)boxed).Next.Value ^ 71;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Packet? SeedNested(int x)
    {
        Packet packet;
        packet.Leaf = Make(x);
        packet.Watch = new WeakReference<Payload>(packet.Leaf.Item);
        return (Packet?)(object)packet;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool HoldNested(ref Witness witness, int x)
    {
        Packet? value = SeedNested(x);
        GC.Collect(0);
        Collect();
        Packet packet = (Packet)(object)value;
        witness.Watch = packet.Watch;
        return packet.Watch.TryGetTarget(out var item) && item == packet.Leaf.Item && item.Value == x;
    }

    public static int Nested(int x)
    {
        Witness witness = default;
        if (!HoldNested(ref witness, x)) return -19;
        return Released(ref witness) ? x ^ 73 : -20;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Throwing(Cell? value, ref Witness witness, int x)
    {
        Collect();
        if (!Inspect(value, ref witness, x)) throw new ArgumentException();
        throw new InvalidOperationException();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Fire(ref Witness witness, int x) => Throwing(Seed(ref witness, x), ref witness, x);

    public static int Unwind(int x)
    {
        Witness witness = default;
        try { Fire(ref witness, x); }
        catch (InvalidOperationException) { return Released(ref witness) ? x ^ 79 : -21; }
        return -22;
    }
}
