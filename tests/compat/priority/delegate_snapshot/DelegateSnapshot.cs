using System;
using System.Runtime.CompilerServices;

public static class DelegateSnapshotCases
{
    private sealed class Publisher
    {
        public Action<int> Handlers;

        public void Replace(int value)
        {
            total = unchecked(total * 13 + value + 8);
            // Remove even the listeners which the outer dispatch has not reached.
            Changed -= Handlers;
            Changed += new Receiver { Digit = 9 }.Record;
            Collect();
            Handlers(value ^ 17);
            if (value < 0) throw new ArgumentException();
        }

        public event Action<int> Changed
        {
            add => Handlers += value;
            remove => Handlers -= value;
        }
    }

    private sealed class Receiver
    {
        public int Digit;

        public void Record(int value)
        {
            total = unchecked(total * 13 + Digit + value);
        }
    }

    private static int total;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Publisher Subscribe()
    {
        var source = new Publisher();
        var first = new Receiver { Digit = 2 };
        var second = new Receiver { Digit = 7 };
        source.Changed += first.Record;
        source.Changed += second.Record;
        source.Changed += first.Record;
        source.Changed -= first.Record;
        return source;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Collect()
    {
        GC.Collect();
    }

    public static int SuspendedSpan(int x)
    {
        total = 0;
        // Keep only the span in the suspended frame. Reuse it across two
        // collections so the compiler must retain it beyond the first call.
        ReadOnlySpan<Delegate> pending = Subscribe().Handlers.GetInvocationList();
        try
        {
            Collect();
            ((Action<int>)Delegate.Combine(pending))(x);
        }
        finally
        {
            GC.Collect(0);
        }
        ((Action<int>)Delegate.Combine(pending))(x ^ 31);
        return total;
    }

    private static int Echo(int value) => value;

    public static int MixedSpan(int x)
    {
        total = 0;
        ReadOnlySpan<Delegate> pending = new Delegate[]
        {
            new Action<int>(new Receiver { Digit = 3 }.Record),
            null,
            new Func<int, int>(Echo)
        };
        Collect();
        try
        {
            Delegate.Combine(pending);
            return -1;
        }
        catch (ArgumentException)
        {
            Subscribe().Handlers(x);
            return total;
        }
    }

    public static int ReceiverAliases(int x)
    {
        total = 0;
        ReadOnlySpan<Delegate> handlers = Subscribe().Handlers.GetInvocationList();
        char[] data = new char[10];
        Span<char> outer = data.AsSpan(1, 8);
        ref Span<char> writable = ref outer;
        ReadOnlySpan<char> view = writable[1..^1];
        ref readonly ReadOnlySpan<char> borrowed = ref view;
        // The two character receivers must keep their identities while the
        // delegate span is the only owner of the snapshot during collection.
        try
        {
            Collect();
            ((Action<int>)Delegate.Combine(handlers))(x ^ 23);
        }
        finally
        {
            GC.Collect(0);
        }
        writable[2 + (x & 1)] = (char)(x ^ 0xDA70);
        ref readonly char unit = ref borrowed[1..^1][x & 1];
        ((Action<int>)Delegate.Combine(handlers))(x);
        GC.Collect(0);
        data[3 + (x & 1)] = (char)(unit ^ 0x32);
        ((Action<int>)Delegate.Combine(handlers))(unit);
        return total ^ unit;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Publisher MutableSource()
    {
        var source = new Publisher();
        var tail = new Receiver { Digit = 6 };
        source.Changed += source.Replace;
        source.Changed += tail.Record;
        source.Changed += new Receiver { Digit = 4 }.Record;
        source.Changed += tail.Record;
        return source;
    }

    public static int ReentrantSnapshot(int x)
    {
        total = 0;
        var source = MutableSource();
        ReadOnlySpan<Delegate> saved = source.Handlers.GetInvocationList();
        try
        {
            source.Handlers(x & int.MaxValue);
            source.Handlers(x);
        }
        finally
        {
            Collect();
        }
        // The live event has one replacement. The span still has both copies
        // of the original tail, separated by a distinct receiver.
        ((Action<int>)Delegate.Combine(saved))((x ^ 37) & int.MaxValue);
        source.Handlers(x ^ 53);
        return total;
    }

    public static int MutatingThrow(int x)
    {
        total = 0;
        var source = MutableSource();
        ReadOnlySpan<Delegate> saved = source.Handlers.GetInvocationList();
        try
        {
            source.Handlers(x | int.MinValue);
        }
        catch (ArgumentException)
        {
            total = unchecked(total * 13 + 5);
            Collect();
            source.Handlers(x);
        }
        // The exception interrupted the original tail without undoing the
        // event update. Replay the old list after the catch has unwound.
        ((Action<int>)Delegate.Combine(saved))(x & int.MaxValue);
        return total;
    }

    public static int AfterRemoval(int x)
    {
        total = 0;
        var source = Subscribe();
        var snapshot = source.Handlers.GetInvocationList();
        source.Changed -= source.Handlers;
        GC.Collect();
        source.Handlers?.Invoke(19);
        ((Action<int>)snapshot[0])(x);
        ((Action<int>)snapshot[1])(x ^ 31);
        return total;
    }

    public static int MutatedArray(int x)
    {
        total = 0;
        var source = Subscribe();
        var snapshot = source.Handlers.GetInvocationList();
        snapshot[0] = null;
        snapshot[1] = source.Handlers;
        source.Handlers = null;
        GC.Collect(0);
        ((Action<int>)Delegate.Combine(snapshot))(x);
        return total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Watch(Publisher source)
    {
        var receiver = new Receiver { Digit = 5 };
        source.Changed += receiver.Record;
        return new WeakReference(receiver);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Dispatch(int x)
    {
        var source = Subscribe();
        var removed = Watch(source);
        var snapshot = source.Handlers.GetInvocationList();
        source.Handlers = null;
        snapshot[2] = null;
        GC.Collect();
        ((Action<int>)Delegate.Combine((ReadOnlySpan<Delegate>)snapshot))(x);
        return removed;
    }

    public static int ClearedSlot(int x)
    {
        total = 0;
        var removed = Dispatch(x);
        // Check the weak target only after the snapshot frame has returned.
        GC.Collect();
        return removed.IsAlive ? -99 : total;
    }
}
