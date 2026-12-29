using System;
using System.Runtime.CompilerServices;
using System.Threading;

public static class EventCases
{
    private delegate void Sink(int value);

    private sealed class Publisher
    {
        public event Action<int> Changed;
        public Action<int> Field;
        public Action<int> Backup;
        public int Offset;
        public event Sink Settled;
        public event Action Signal;
        public void Complete(int x) => Settled?.Invoke(x);
        public void Wake() => Signal?.Invoke();
        public Action<int> Drain() => Interlocked.Exchange(ref Changed, null);

        // The corruption tests redirect a real ldflda to each of these fields.
        public readonly Action<int> Readonly = null;
        public Sink Other = null;
        public static Action<int> Shared = null;
        public static event Action<int> Global;
        public void Fire(int x) => Changed?.Invoke(x);
        public void Clear() => Changed = null;
        public static void Raise(int x) => Global?.Invoke(x);
        public static void Reset() => Global = null;
    }

    private sealed class Alternate
    {
        public Action<int> Field = null;
    }

    private sealed class Listener
    {
        public int Value;
        public void Add(int x) => total += x + Value;
        public void Fold(int x) => total = unchecked(13 * total + x + Value);
        public void Ping() => total += Value;
    }

    private static int total;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Wire(Publisher p, bool detach)
    {
        var listener = new Listener { Value = 23 };
        p.Changed += listener.Add;
        if (detach) p.Changed -= listener.Add;
        return new WeakReference(listener);
    }

    public static int Instance(int x)
    {
        total = 0;
        var p = new Publisher();
        var hold = Wire(p, false);
        var drop = Wire(p, true);
        GC.Collect();
        if (!hold.IsAlive || drop.IsAlive) return -101;
        p.Fire(x);
        p.Clear();
        GC.Collect();
        p.Fire(x);
        return hold.IsAlive ? -102 : total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Capture(Publisher p, bool detach)
    {
        var listener = new Listener { Value = 43 };
        Action<int> relay = v => listener.Add(v + 7);
        p.Changed += relay;
        if (detach) p.Changed -= relay;
        return new WeakReference(listener);
    }

    public static int Captured(int x)
    {
        total = 0;
        var p = new Publisher();
        var hold = Capture(p, false);
        var drop = Capture(p, true);
        GC.Collect();
        if (!hold.IsAlive || drop.IsAlive) return -201;
        p.Fire(x);
        p.Clear();
        GC.Collect();
        p.Fire(x);
        return hold.IsAlive ? -202 : total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference CaptureGlobal(bool detach)
    {
        var listener = new Listener { Value = 73 };
        Action<int> relay = v => listener.Add(v + 1);
        Publisher.Global += relay;
        if (detach) Publisher.Global -= relay;
        return new WeakReference(listener);
    }

    public static int Static(int x)
    {
        total = 0;
        Publisher.Reset();
        var hold = CaptureGlobal(false);
        var drop = CaptureGlobal(true);
        GC.Collect();
        if (!hold.IsAlive || drop.IsAlive) return -301;
        Publisher.Raise(x);
        Publisher.Reset();
        GC.Collect();
        return hold.IsAlive ? -302 : total;
    }

    public static int Identity(int x)
    {
        var p = new Publisher();
        var listener = new Listener();
        Action<int> a = listener.Add;
        Action<int> b = listener.Add;
        if (a != b || ReferenceEquals(a, b)) return -401;
        p.Field = a;
        if (!ReferenceEquals(Interlocked.CompareExchange(ref p.Field, null, b), a)) return -402;
        if (p.Field == null) return -403;
        if (!ReferenceEquals(Interlocked.CompareExchange(ref p.Field, null, a), a)) return -404;
        return p.Field != null ? -405 : x ^ 124;
    }

    public static int EqualDistinct(int x)
    {
        var listener = new Listener();
        Action<int> a = listener.Add;
        Action<int> b = listener.Add;
        return a == b && !ReferenceEquals(a, b) ? x ^ 991 : -501;
    }

    public static int LastSequence(int x)
    {
        total = 0;
        var p = new Publisher();
        var a = new Listener { Value = 1 };
        var b = new Listener { Value = 2 };
        var c = new Listener { Value = 3 };
        var pair = new Action<int>(a.Fold) + b.Fold;
        p.Changed += pair;
        p.Changed += c.Fold;
        p.Changed += pair;
        p.Changed -= new Action<int>(a.Fold) + b.Fold;
        p.Fire(x);
        return total;
    }

    public static int NamedAndPlain(int x)
    {
        total = 0;
        var p = new Publisher();
        var listener = new Listener { Value = 11 };
        p.Settled += listener.Add;
        p.Settled += listener.Add;
        p.Settled -= listener.Add;
        p.Signal += listener.Ping;
        p.Complete(x);
        p.Wake();
        p.Settled -= listener.Add;
        p.Signal -= listener.Ping;
        p.Complete(x);
        p.Wake();
        return total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference LinkCycle()
    {
        var p = new Publisher { Offset = 9 };
        var listener = new Listener();
        p.Changed += v => listener.Add(v + p.Offset);
        return new WeakReference(listener);
    }

    public static int DeadCycle(int x)
    {
        var watch = LinkCycle();
        GC.Collect();
        return watch.IsAlive ? -601 : x ^ 309;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void DrainAndFire(Publisher p, int x)
    {
        var snapshot = p.Drain();
        GC.Collect();
        snapshot(x);
        p.Fire(x);
    }

    public static int Snapshot(int x)
    {
        total = 0;
        var p = new Publisher();
        var watch = Capture(p, false);
        DrainAndFire(p, x);
        GC.Collect();
        p.Fire(x);
        return watch.IsAlive ? -701 : total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Publisher MakePublisher()
    {
        var listener = new Listener { Value = 97 };
        var p = new Publisher();
        p.Field = v => listener.Add(v + 3);
        return p;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Action<int> CollectAndClear()
    {
        GC.Collect();
        return null;
    }

    public static int OnlyAddress(int x)
    {
        total = 0;
        // While the second argument is evaluated only the interior address
        // keeps the publisher and its captured listener alive.
        var previous = Interlocked.Exchange(ref MakePublisher().Field, CollectAndClear());
        GC.Collect();
        previous(x);
        return total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Action<int> Replace(Publisher p)
    {
        p.Field = new Listener { Value = 103 }.Add;
        GC.Collect();
        return null;
    }

    public static int ReplacedDuringCall(int x)
    {
        total = 0;
        var p = MakePublisher();
        var old = p.Field;
        var actual = Interlocked.CompareExchange(ref p.Field, Replace(p), old);
        if (!ReferenceEquals(actual, p.Field) || ReferenceEquals(old, actual)) return -801;
        actual(x);
        return total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool ClearArgument(Action<int> value, Action<int> expected)
    {
        return ReferenceEquals(Interlocked.Exchange(ref value, null), expected) && value == null;
    }

    public static int LocalIdentity(int x)
    {
        var listener = new Listener();
        Action<int> a = listener.Add;
        Action<int> b = listener.Add;
        Action<int> slot = a;
        if (!ReferenceEquals(Interlocked.CompareExchange(ref slot, null, b), a)) return -901;
        if (!ClearArgument(slot, a)) return -902;
        if (!ReferenceEquals(Interlocked.CompareExchange(ref slot, null, a), a)) return -903;
        return slot == null ? x ^ 455 : -904;
    }

    private static Action<int> Effect()
    {
        total++;
        return null;
    }

    public static int NullReceiver(int x)
    {
        total = 0;
        Publisher p = null;
        try
        {
            Interlocked.Exchange(ref p.Field, Effect());
            return -1001;
        }
        catch (NullReferenceException)
        {
            return total == 0 ? x ^ 414 : -1002;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference AttachClone(Publisher p)
    {
        var listener = new Listener { Value = 137 };
        Action<int> relay = x => listener.Add(x);
        var copy = (Action<int>)relay.Clone();
        // Removing the equal clone releases this subscription. The same
        // clone cannot replace the original in a reference comparison.
        p.Changed += relay;
        p.Changed -= copy;
        p.Field = relay;
        Interlocked.CompareExchange(ref p.Field, null, copy);
        return new WeakReference(listener);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void InvokeAndClear(Publisher p, int x)
    {
        p.Fire(x);
        p.Field(x);
        p.Field = null;
    }

    public static int CloneRelease(int x)
    {
        total = 0;
        var p = new Publisher();
        var watch = AttachClone(p);
        GC.Collect();
        if (!watch.IsAlive) return -1201;
        InvokeAndClear(p, x);
        GC.Collect();
        p.Fire(x);
        return watch.IsAlive ? -1202 : total;
    }

    public static int SelectedSlot(int x)
    {
        total = 0;
        var p = MakePublisher();
        p.Backup = new Listener { Value = 211 }.Add;
        // The two paths have the same type, but the location must follow
        // the executed branch, including across the nested collection.
        var previous = Interlocked.Exchange(
            ref ((x & 1) == 0 ? ref p.Field : ref p.Backup), CollectAndClear());
        GC.Collect();
        previous(x);
        if ((x & 1) == 0 ? p.Field != null || p.Backup == null : p.Backup != null || p.Field == null)
            return -1301;
        return total;
    }

    public static int ExchangeSlot(int x)
    {
        total = 0;
        var p = MakePublisher();
        var previous = Interlocked.Exchange(ref p.Field, null);
        if (p.Field != null) return -1101;
        previous(x);
        return total;
    }
}
