using System;
using System.Runtime.CompilerServices;

internal sealed class Payload
{
    internal readonly int Value;

    internal Payload(int value) => Value = value;
}

internal struct Links
{
    internal Payload Item;
    internal WeakReference<Payload> Watch;
}

internal struct Packet<T>
{
    internal T Stamp;
    internal Links Roots;
}

internal struct Direct<T>
{
    internal T Stamp;
    internal Payload Item;
    internal WeakReference<Payload> Watch;
}

internal struct Witness
{
    internal WeakReference Alias;
}

public static class GenericRoots
{
    private static void Collect()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Packet<int> Wrap(int x)
    {
        var target = new Payload(x);
        var links = new Links { Item = target, Watch = new WeakReference<Payload>(target) };
        return new Packet<int> { Stamp = x, Roots = links };
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Matches(Packet<int> packet)
    {
        Collect();
        return packet.Roots.Watch.TryGetTarget(out var target) && target == packet.Roots.Item &&
            target.Value == packet.Stamp;
    }

    public static int Returned(int x)
    {
        var packet = Wrap(x);
        if (!Matches(packet)) return -1;
        return x ^ 11;
    }

    public static int Nested(int x)
    {
        var packet = Wrap(x);
        if (packet.Stamp != x) return -1;
        return packet.Roots.Item.Value ^ 13;
    }

    public static int Plain(int x)
    {
        Direct<int> packet = default;
        packet.Stamp = x;
        packet.Item = new Payload(x);
        Collect();
        return packet.Stamp == packet.Item.Value ? x ^ 17 : -1;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Publish(ref Links slot, int x)
    {
        var payload = new Payload(x);
        slot.Item = payload;
        slot.Watch = new WeakReference<Payload>(payload);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Live(ref Links slot, int x)
    {
        return slot.Watch.TryGetTarget(out var item) && item == slot.Item && item.Value == x;
    }

    public static int ClearLeaf(int x)
    {
        Packet<int> packet = default;
        Publish(ref packet.Roots, x);
        Collect();
        if (!Live(ref packet.Roots, x)) return -2;
        packet.Roots.Item = null;
        Collect();
        if (packet.Roots.Watch.TryGetTarget(out var old) || old != null) return -3;
        return x ^ 19;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Packet<int> Rewrite(Packet<int> copy, int x)
    {
        copy.Stamp = x;
        copy.Roots = default;
        Collect();
        Publish(ref copy.Roots, x);
        return copy;
    }

    public static int Copy(int x)
    {
        var packet = Wrap(x);
        var other = Rewrite(packet, x ^ 7);
        Collect();
        if (!Matches(packet) || !Matches(other) || packet.Stamp != x || other.Stamp != (x ^ 7)) return -4;
        if (packet.Roots.Item == other.Roots.Item) return -5;
        return x ^ 23;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Change(ref Packet<int> slot, int x)
    {
        slot = Wrap(x);
    }

    public static int Overwrite(int x)
    {
        Packet<int> packet = default;
        ref var alias = ref packet.Roots;
        Publish(ref alias, x ^ 5);
        var first = alias.Watch;
        Change(ref packet, x);
        Collect();
        if (!Live(ref alias, x)) return -6;
        if (first.TryGetTarget(out var old) || old != null) return -7;
        return x ^ 29;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Packet<string> Label(int x)
    {
        Packet<string> slot = default;
        slot.Stamp = "retained";
        Publish(ref slot.Roots, x);
        return slot;
    }

    public static int DifferentLayouts(int x)
    {
        var text = Label(x);
        var number = Wrap(x ^ 5);
        Collect();
        if (text.Stamp != "retained" || number.Stamp != (x ^ 5)) return -8;
        if (!Live(ref text.Roots, x) || !Live(ref number.Roots, x ^ 5)) return -9;
        return x ^ 31;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Move(ref Packet<object> slot, int x)
    {
        var item = new Payload(x);
        slot.Roots.Watch = new WeakReference<Payload>(item);
        slot.Stamp = item;
    }

    public static int Variable(int x)
    {
        Packet<object> packet = default;
        Move(ref packet, x);
        Collect();
        if (!Held(ref packet)) return -10;
        packet.Stamp = null;
        Collect();
        if (packet.Roots.Watch.TryGetTarget(out var old) || old != null) return -11;
        return x ^ 37;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Held(ref Packet<object> slot)
    {
        return slot.Roots.Watch.TryGetTarget(out var item) && item == slot.Stamp;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int CollectAndReturn(int x)
    {
        Collect();
        return x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Equal(Packet<int> packet, int expected)
    {
        return packet.Stamp == expected && Live(ref packet.Roots, expected);
    }

    public static int Stack(int x)
    {
        // The first argument is still on the evaluation stack when the
        // second argument requests collection.
        if (!Equal(Wrap(x), CollectAndReturn(x))) return -12;
        return x ^ 41;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Reassign(Packet<int> incoming, int x)
    {
        Publish(ref incoming.Roots, x);
        Collect();
        if (!Live(ref incoming.Roots, x)) return false;
        var first = incoming.Roots.Watch;
        incoming = Wrap(x ^ 5);
        Collect();
        return !first.TryGetTarget(out var old) && old == null && Live(ref incoming.Roots, x ^ 5);
    }

    public static int Argument(int x)
    {
        return Reassign(default, x) ? x ^ 43 : -13;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Seed(ref Direct<int> packet, int x)
    {
        var item = new Payload(x);
        packet.Stamp = x;
        packet.Item = item;
        packet.Watch = new WeakReference<Payload>(item);
    }

    public static int DirectWeak(int x)
    {
        Direct<int> slot = default;
        Seed(ref slot, x);
        GC.Collect(0);
        if (!slot.Watch.TryGetTarget(out var target) || target != slot.Item || target.Value != x) return -14;
        target = null;
        slot.Item = null;
        Collect();
        if (slot.Watch.TryGetTarget(out target) || target != null) return -15;
        return x ^ 47;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Packet<T> Forward<T>(Packet<T> packet)
    {
        Collect();
        return packet;
    }

    public static int GenericMethod(int x)
    {
        var integer = Forward(Wrap(x));
        var text = Forward(Label(x ^ 7));
        if (integer.Stamp != x || text.Stamp != "retained") return -16;
        if (!Live(ref integer.Roots, x) || !Live(ref text.Roots, x ^ 7)) return -17;
        return x ^ 53;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Observe(ref Direct<int> slot, ref Witness witness, int x)
    {
        var wrapper = new WeakReference<Payload>(new Payload(x));
        slot.Watch = wrapper;
        witness.Alias = new WeakReference(wrapper);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Empty(ref Direct<int> slot, ref Witness witness)
    {
        return slot.Watch != null && slot.Watch == witness.Alias.Target &&
            !slot.Watch.TryGetTarget(out var target) && target == null;
    }

    public static int Wrapper(int x)
    {
        Direct<int> slot = default;
        Witness witness = default;
        Observe(ref slot, ref witness, x);
        Collect();
        if (!Empty(ref slot, ref witness)) return -18;
        slot = default;
        Collect();
        if (witness.Alias.IsAlive) return -19;
        return x ^ 59;
    }
}
