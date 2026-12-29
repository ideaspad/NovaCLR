using System;
using System.Runtime.CompilerServices;

internal sealed class Payload
{
    internal readonly int Value;

    internal Payload(int value) => Value = value;
}

internal struct Strong
{
    internal Payload[] Values;
    internal WeakReference<Payload> Watch;
}

internal struct Weak
{
    internal WeakReference<Payload>[] Values;
    internal WeakReference Watch;
}

internal struct Bundle
{
    internal Strong Strong;
    internal Weak Weak;
}

internal sealed class Envelope
{
    internal Payload[] Values;
    internal WeakReference<Payload> Observer;
}

internal sealed class Number<T>
{
    internal readonly int Value;

    public Number(int value) => Value = value;
}

internal struct Generic
{
    internal Number<int>[] Values;
    internal WeakReference<Number<int>>[] Watches;
    internal WeakReference<Number<int>> Alias;
}

public static class NestedReferences
{
    private static void Collect()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Publish(ref Strong slot, int value)
    {
        var item = new Payload(value);
        slot.Values[0] = item;
        slot.Watch = new WeakReference<Payload>(item);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Matches(ref Strong slot, int value)
    {
        return slot.Watch.TryGetTarget(out var item) && item == slot.Values[0] && item.Value == value;
    }

    public static int StrongSlot(int x)
    {
        Bundle owner = default;
        owner.Strong.Values = new Payload[1];
        Collect();
        Collect();
        Publish(ref owner.Strong, x);
        GC.Collect(0);
        if (!Matches(ref owner.Strong, x)) return -1;
        owner.Strong.Values[0] = null;
        Collect();
        if (owner.Strong.Watch.TryGetTarget(out var old) || old != null) return -2;
        return x ^ 11;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Install(ref Weak slot, int value)
    {
        var wrapper = new WeakReference<Payload>(new Payload(value));
        slot.Values[0] = wrapper;
        slot.Watch = new WeakReference(wrapper);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Empty(ref Weak slot)
    {
        var wrapper = slot.Values[0];
        return wrapper != null && wrapper == slot.Watch.Target && !wrapper.TryGetTarget(out var old) && old == null;
    }

    public static int WeakSlot(int x)
    {
        Bundle owner = default;
        owner.Weak.Values = new WeakReference<Payload>[1];
        Collect();
        Collect();
        Install(ref owner.Weak, x);
        GC.Collect(0);
        if (!Empty(ref owner.Weak)) return -3;
        owner.Weak.Values = null;
        Collect();
        if (owner.Weak.Watch.IsAlive) return -4;
        return x ^ 13;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Transfer(Bundle[] owners)
    {
        // Leave the frame holding the value-copy temporary before collecting.
        owners[1] = owners[0];
        owners[0] = default;
    }

    public static int StructArray(int x)
    {
        var owners = new Bundle[2];
        owners[0].Strong.Values = new Payload[1];
        owners[0].Weak.Values = new WeakReference<Payload>[1];
        Collect();
        Collect();
        Publish(ref owners[0].Strong, x);
        Install(ref owners[0].Weak, x);
        Transfer(owners);
        GC.Collect(0);
        if (!Matches(ref owners[1].Strong, x) || !Empty(ref owners[1].Weak)) return -5;
        owners[1].Strong.Values = null;
        owners[1].Weak.Values = null;
        Collect();
        if (owners[1].Weak.Watch.IsAlive || owners[1].Strong.Watch.TryGetTarget(out var old) || old != null) return -6;
        return x ^ 17;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Replace(ref Payload[] values, int value)
    {
        values = new[] { new Payload(value) };
        Collect();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Reset(ref WeakReference<Payload>[] values)
    {
        values = null;
        Collect();
    }

    public static int Borrow(int x)
    {
        var owners = new Bundle[1];
        owners[0].Strong.Values = new Payload[1];
        Publish(ref owners[0].Strong, x);
        Replace(ref owners[0].Strong.Values, x ^ 3);
        if (owners[0].Strong.Values[0].Value != (x ^ 3) ||
            owners[0].Strong.Watch.TryGetTarget(out var gone) || gone != null) return -7;
        owners[0].Weak.Values = new WeakReference<Payload>[1];
        Install(ref owners[0].Weak, x);
        Collect();
        if (!Empty(ref owners[0].Weak)) return -8;
        Reset(ref owners[0].Weak.Values);
        if (owners[0].Weak.Values != null || owners[0].Weak.Watch.IsAlive) return -9;
        return x ^ 19;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Fill(Envelope owner, int x)
    {
        var value = new Payload(x);
        owner.Values[0] = value;
        owner.Observer = new WeakReference<Payload>(value);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Alive(Envelope owner, int x)
    {
        return owner.Observer.TryGetTarget(out var value) && owner.Values[0] == value && value.Value == x;
    }

    public static int OrdinaryField(int x)
    {
        var owner = new Envelope { Values = new Payload[1] };
        Collect();
        Collect();
        if (GC.GetGeneration(owner.Values) == 0) return -10;
        Fill(owner, x);
        GC.Collect(0);
        if (!Alive(owner, x)) return -11;
        owner.Values = null;
        Collect();
        if (owner.Observer.TryGetTarget(out var old) || old != null) return -12;
        return x ^ 23;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Inspect(in Payload[] values)
    {
        Collect();
        return values[0].Value;
    }

    public static int WriteBack(int x)
    {
        var owners = new Bundle[1];
        owners[0].Strong.Values = new Payload[1];
        Publish(ref owners[0].Strong, x);
        ref var alias = ref owners[0].Strong.Values;
        owners[0] = default;
        if (alias != null) return -13;
        Replace(ref alias, x);
        if (Inspect(in owners[0].Strong.Values) != x) return -14;
        return x ^ 29;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object MakeBox(int x)
    {
        Bundle owner = default;
        owner.Strong.Values = new Payload[1];
        owner.Weak.Values = new WeakReference<Payload>[1];
        Publish(ref owner.Strong, x);
        Install(ref owner.Weak, x);
        return owner;
    }

    public static int Boxed(int x)
    {
        var box = MakeBox(x);
        Collect();
        var first = (Bundle)box;
        var second = first;
        first.Strong.Values = null;
        first.Weak.Values = null;
        Collect();
        if (!Matches(ref second.Strong, x) || !Empty(ref second.Weak)) return -15;
        return x ^ 31;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Seed(ref Generic slot, int x)
    {
        var payload = new Number<int>(x);
        slot.Values[0] = payload;
        slot.Watches[0] = new WeakReference<Number<int>>(payload);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Check(ref Generic slot, int x)
    {
        return slot.Watches[0].TryGetTarget(out var item) && slot.Values[0] == item && item.Value == x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Drop(ref Number<int>[] values)
    {
        values = null;
        Collect();
    }

    public static int Closed(int x)
    {
        Generic owner = default;
        owner.Values = new Number<int>[1];
        owner.Watches = new WeakReference<Number<int>>[1];
        Collect();
        Collect();
        Seed(ref owner, x);
        GC.Collect(0);
        if (!Check(ref owner, x)) return -16;
        owner.Alias = owner.Watches[0];
        if (owner.Alias != owner.Watches[0]) return -22;
        owner.Watches = null;
        Drop(ref owner.Values);
        if (owner.Values != null || owner.Watches != null) return -23;
        if (owner.Alias == null || owner.Alias.TryGetTarget(out var old) || old != null) return -17;
        return x ^ 37;
    }

    public static int RejectedStore(int x)
    {
        Bundle owner = default;
        owner.Weak.Values = new WeakReference<Payload>[1];
        Install(ref owner.Weak, x);
        Collect();
        object[] view = owner.Weak.Values;
        try
        {
            view[0] = new WeakReference<object>(new object());
            return -18;
        }
        catch (ArrayTypeMismatchException)
        {
            Collect();
            if (!Empty(ref owner.Weak)) return -19;
            return x ^ 41;
        }
    }

    public static int RejectedIndex(int x)
    {
        Bundle owner = default;
        owner.Strong.Values = new Payload[1];
        Publish(ref owner.Strong, x);
        object[] view = owner.Strong.Values;
        try
        {
            view[1] = new object();
            return -20;
        }
        catch (IndexOutOfRangeException)
        {
            Collect();
            if (!Matches(ref owner.Strong, x)) return -21;
            return x ^ 43;
        }
    }
}
