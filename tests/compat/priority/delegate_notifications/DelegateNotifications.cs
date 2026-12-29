using System;
using System.Runtime.CompilerServices;
using System.Runtime.ExceptionServices;

public static class DelegateNotificationCases
{
    private static int trace;

    private sealed class Dispatcher
    {
        public UnhandledExceptionEventHandler Pending;
        public int Mode;

        public void Detach(object sender, UnhandledExceptionEventArgs args)
        {
            trace = unchecked(trace * 31 + 2);
            AppDomain.CurrentDomain.UnhandledException -= Pending;
            Pending = null;
            GC.Collect();
            if (Mode == 2)
            {
                Subscribe(1);
                ExceptionHandling.RaiseAppDomainUnhandledExceptionEvent((int)args.ExceptionObject ^ 23);
                GC.Collect(0);
            }
            if (Mode == 1) throw new ArgumentException();
        }
    }

    private sealed class Recorder
    {
        public int Digit;

        public void Record(object sender, UnhandledExceptionEventArgs args)
        {
            if (sender != null || !args.IsTerminating) throw new InvalidOperationException();
            trace = unchecked(trace * 31 + Digit + (int)args.ExceptionObject);
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Subscribe(int mode)
    {
        var source = new Dispatcher { Mode = mode };
        var target = new Recorder { Digit = 3 };
        source.Pending = source.Detach;
        source.Pending += target.Record;
        source.Pending += new Recorder { Digit = 7 }.Record;
        source.Pending += target.Record;
        AppDomain.CurrentDomain.UnhandledException += source.Pending;
        return new WeakReference(target);
    }

    private static int Notify(int x, int mode)
    {
        trace = 0;
        var watch = Subscribe(mode);
        GC.Collect();
        ExceptionHandling.RaiseAppDomainUnhandledExceptionEvent(x);
        GC.Collect();
        ExceptionHandling.RaiseAppDomainUnhandledExceptionEvent(x ^ 65);
        return watch.IsAlive ? -99 : trace;
    }

    public static int DetachAndCollect(int x) => Notify(x, 0);
    public static int ThrowAndCollect(int x) => Notify(x, 1);
    public static int NestedAndCollect(int x) => Notify(x, 2);

    public static int DynamicNotification(int x)
    {
        var callback = new Func<int, int>(NestedAndCollect);
        return (int)callback.DynamicInvoke(x);
    }

    private class Root
    {
        public int Value;
        public virtual int Apply(int x) => Value = unchecked(Value * 7 + x);
    }

    private class Middle : Root
    {
        public override int Apply(int x) => Value = unchecked(Value * 11 + x + 1);
    }

    private sealed class Leaf : Middle
    {
        public override int Apply(int x)
        {
            GC.Collect();
            return Value = unchecked(Value * 17 + x + 3);
        }
    }

    private sealed class Shadow : Middle
    {
        public new int Apply(int x) => Value = unchecked(Value * 19 + x + 5);
    }

    public static int OpenVirtual(int x)
    {
        var source = new Func<int, int>(new Root().Apply);
        var open = (Func<Root, int, int>)Delegate.CreateDelegate(typeof(Func<Root, int, int>), source.Method);
        var pair = open + open;
        int total = open.Target == null ? 97 : 0;
        total = unchecked(total * 31 + open(new Root { Value = 5 }, x));
        total = unchecked(total * 31 + open(new Middle { Value = 5 }, x));
        total = unchecked(total * 31 + pair(new Leaf { Value = 5 }, x));
        total = unchecked(total * 31 + open(new Shadow { Value = 5 }, x));
        try { total ^= open(null, x); }
        catch (NullReferenceException) { total ^= 0x41; }
        return total;
    }

    public static int DerivedOpen(int x)
    {
        var source = new Func<int, int>(new Middle().Apply);
        var open = (Func<Middle, int, int>)Delegate.CreateDelegate(typeof(Func<Middle, int, int>), source.Method);
        int total = open(new Leaf { Value = 2 }, x);
        if (Delegate.CreateDelegate(typeof(Func<Root, int, int>), source.Method, false) == null)
            total ^= 0x400;
        try { Delegate.CreateDelegate(typeof(Func<Root, int, int>), source.Method, true); }
        catch (ArgumentException) { total ^= 0x800; }
        return total;
    }

    private static Func<Root, int, int> saved;

    // Each entry is resolved independently by the host. This tests the
    // verified target graph after the binding plan has gone out of scope.
    public static int SaveOpen(int x)
    {
        var source = new Func<int, int>(new Root().Apply);
        saved = (Func<Root, int, int>)Delegate.CreateDelegate(typeof(Func<Root, int, int>), source.Method);
        return saved(new Root { Value = x }, 12);
    }

    public static int CallSaved(int x)
    {
        GC.Collect();
        return saved(new Leaf { Value = 9 }, x);
    }

    private sealed class Failing : Root
    {
        public override int Apply(int x)
        {
            trace = unchecked(trace * 17 + x);
            GC.Collect();
            throw new InvalidOperationException();
        }
    }

    private static int Tail(Root receiver, int x)
    {
        trace = unchecked(trace * 17 + 29);
        return receiver.Value ^ x;
    }

    public static int StopOnFailure(int x)
    {
        trace = 0;
        var source = new Func<int, int>(new Root().Apply);
        var open = (Func<Root, int, int>)Delegate.CreateDelegate(typeof(Func<Root, int, int>), source.Method);
        var both = open + new Func<Root, int, int>(Tail);
        try { both(new Failing(), x); }
        catch (InvalidOperationException) { trace = unchecked(trace * 17 + 7); }
        try { both(null, x); }
        catch (NullReferenceException) { trace = unchecked(trace * 17 + 13); }
        return trace ^ both(new Middle { Value = 5 }, 1);
    }

    public static int DynamicVirtual(int x)
    {
        trace = 0;
        var source = new Func<int, int>(new Root().Apply);
        var open = (Func<Root, int, int>)Delegate.CreateDelegate(typeof(Func<Root, int, int>), source.Method);
        try { open.DynamicInvoke(new Failing(), x); }
        catch (System.Reflection.TargetInvocationException error)
        {
            if (error.InnerException is InvalidOperationException) trace ^= 71;
        }
        try { open.DynamicInvoke(new Recorder(), x); }
        catch (ArgumentException) { trace ^= 35; }
        return unchecked(trace * 31 + (int)open.DynamicInvoke(new Leaf { Value = 7 }, x));
    }
}

// A first-chance callback runs inside a still-suspended exception search.
// Entering DynamicInvoke cannot by itself make that outer operation GC-safe.
public static class DelegateNotificationBoundary
{
    private static int value;

    private static int Collect(int x)
    {
        GC.Collect();
        return x ^ 11;
    }

    private static void FirstChance(object sender, FirstChanceExceptionEventArgs args)
    {
        AppDomain.CurrentDomain.FirstChanceException -= new EventHandler<FirstChanceExceptionEventArgs>(FirstChance);
        var nested = new Func<int, int>(Collect);
        value = (int)nested.DynamicInvoke(value);
    }

    public static int HiddenCaller(int x)
    {
        value = x;
        AppDomain.CurrentDomain.FirstChanceException += new EventHandler<FirstChanceExceptionEventArgs>(FirstChance);
        try { throw new ArgumentException(); }
        catch (ArgumentException) { return value; }
    }

    public static int Recover(int x) => Collect(x);
}
