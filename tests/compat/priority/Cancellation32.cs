using System;
using System.Threading;

public static class Cancellation32Cases
{
    private sealed class Receiver
    {
        public int Code;
        public int Next() { Code++; return Code + 23; }
        public void Record(object value) { Code = Code * 10 + (int)value; }
        public void Suppress(object value)
        {
            ExecutionContext.SuppressFlow();
            SynchronizationContext.SetSynchronizationContext(null);
            Record(value);
            throw new ArgumentException();
        }
    }

    public static int Stateful(int x)
    {
        using var source = new CancellationTokenSource();
        var target = new Receiver();
        var callback = new Action<object>(target.Record);
        source.Token.Register(callback, 1);
        source.Token.Register(callback, 2, true);
        source.Token.UnsafeRegister(callback, 3);
        GC.Collect();
        source.Cancel();
        source.Token.Register(callback, 4);
        return x ^ target.Code;
    }

    public static int ContextRun(int x)
    {
        var target = new Receiver();
        var original = ExecutionContext.Capture();
        var first = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(first);
        first.Send(new SendOrPostCallback(target.Record), 1);
        ExecutionContext.Run(original, new ContextCallback(target.Record), 2);
        try { ExecutionContext.Run(original, new ContextCallback(target.Suppress), 3); }
        catch (ArgumentException) { x ^= 8; }
        if (ExecutionContext.IsFlowSuppressed() || SynchronizationContext.Current != first) return -1;
        SynchronizationContext.SetSynchronizationContext(null);
        return x ^ target.Code;
    }

    public static int LocalFactory(int x)
    {
        var target = new Receiver();
        var factory = new Func<int>(target.Next);
        using var first = new ThreadLocal<int>(factory);
        using var second = new ThreadLocal<int>(factory, true);
        GC.Collect();
        if (target.Code != 0 || first.IsValueCreated || second.IsValueCreated) return -1;
        if (first.Value != 24 || first.Value != 24 || second.Value != 25) return -2;
        if (first.ToString() != "24" || second.ToString() != "25") return -3;
        return x ^ target.Code;
    }

    public static int SafeDispose(int x)
    {
        var source = new CancellationTokenSource();
        var token = source.Token;
        var sink = new Sink();
        var registration = token.Register(new Action(sink.First));
        source.Dispose();
        if (!registration.Unregister() || registration.Token != token) return -1;
        var inactive = token.Register(new Action(sink.Second));
        if (inactive.Unregister() || inactive.Token.CanBeCanceled) return -2;
        using var active = new CancellationTokenSource();
        using (active.Token.Register(new Action(sink.First))) { x ^= 1; }
        using (ExecutionContext.SuppressFlow()) { if (!ExecutionContext.IsFlowSuppressed()) return -3; }
        if (ExecutionContext.IsFlowSuppressed()) return -4;
        active.Cancel();
        return x ^ sink.Code;
    }

    private sealed class Sink
    {
        public int Code;
        public void First() { Code = Code * 10 + 1; }
        public void Second() { Code = Code * 10 + 2; }
        public void Throw() { throw new InvalidOperationException(); }
    }

    public static int Listeners(int x)
    {
        using var source = new CancellationTokenSource();
        var token = source.Token;
        var sink = new Sink();
        var first = token.Register(new Action(sink.First));
        var second = token.Register(new Action(sink.Second), false);
        if (first == second || first.Token != token || !first.Equals(first) || second.Token != token) return -1;
        GC.Collect();
        source.Cancel();
        source.Cancel();
        if (first.Unregister() || second.Unregister()) return -2;
        var immediate = token.Register(new Action(sink.First), true);
        if (immediate.Token.CanBeCanceled || immediate.Unregister()) return -3;
        first.Dispose();
        second.Dispose();
        return x ^ sink.Code;
    }

    public static int Unregister(int x)
    {
        using var source = new CancellationTokenSource();
        var token = source.Token;
        var sink = new Sink();
        var a = token.Register(new Action(sink.First));
        var b = a;
        if (a != b || a.GetHashCode() != b.GetHashCode()) return -1;
        if (!b.Unregister() || a.Unregister() || a.Token != token) return -2;
        var c = token.Register(new Action(sink.Second));
        if (!c.DisposeAsync().IsCompleted || c.Unregister()) return -3;
        var d = token.Register(new Action(sink.First));
        d.Dispose();
        source.Cancel();
        return x ^ sink.Code;
    }

    public static int ResetCallbacks(int x)
    {
        using var source = new CancellationTokenSource();
        var token = source.Token;
        var sink = new Sink();
        var old = token.Register(new Action(sink.First));
        if (!source.TryReset() || old.Unregister()) return -1;
        token.Register(new Action(sink.Second));
        source.Cancel();
        try { token.Register((Action)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "callback") x ^= 4; }
        return x ^ sink.Code;
    }

    public static int LinkedCallbacks(int x)
    {
        using var source = new CancellationTokenSource();
        var sink = new Sink();
        source.Token.Register(new Action(sink.First));
        using var linked = CancellationTokenSource.CreateLinkedTokenSource(source.Token);
        linked.Token.Register(new Action(sink.Second));
        source.Token.Register(new Action(sink.Second));
        source.Cancel();
        return x ^ sink.Code;
    }

    public static int CallbackErrors(int x)
    {
        var sink = new Sink();
        using var all = new CancellationTokenSource();
        all.Token.Register(new Action(sink.First));
        all.Token.Register(new Action(sink.Throw));
        try { all.Cancel(); }
        catch (AggregateException e) { x ^= e.InnerExceptions.Count; }
        using var single = new CancellationTokenSource();
        single.Token.Register(new Action(sink.Second));
        single.Token.Register(new Action(sink.Throw));
        try { single.Cancel(true); }
        catch (InvalidOperationException) { x ^= 8; }
        return x ^ (sink.Code * 5);
    }

    public static int TimerEdges(int x)
    {
        using var now = new CancellationTokenSource(0);
        using var later = new CancellationTokenSource(TimeSpan.FromMilliseconds(-1));
        using var zero = new CancellationTokenSource(TimeSpan.Zero, TimeProvider.System);
        if (!zero.IsCancellationRequested || !now.IsCancellationRequested || later.IsCancellationRequested) return -1;
        try { new CancellationTokenSource(-2); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "millisecondsDelay") x ^= 1; }
        try { new CancellationTokenSource(TimeSpan.MaxValue); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "delay") x ^= 2; }
        return x;
    }

    public static int LocalValues(int x)
    {
        using var first = new ThreadLocal<int>();
        var second = new ThreadLocal<int>(true);
        if (first.IsValueCreated || second.IsValueCreated || first.Value != 0 || !first.IsValueCreated) return -1;
        first.Value = x;
        second.Value = x ^ 13;
        if (first.Value != x || second.Value != (x ^ 13)) return -2;
        second.Dispose();
        try { return second.Value; }
        catch (ObjectDisposedException) { return first.Value ^ 4; }
    }

    public static int ContextCopy(int x)
    {
        var local = new AsyncLocal<int>();
        var other = new AsyncLocal<int>();
        var original = ExecutionContext.Capture();
        local.Value = x;
        var current = ExecutionContext.Capture();
        if (current != current.CreateCopy() || current != ExecutionContext.Capture()) return -1;
        other.Value = 12;
        local.Value = 42;
        var changed = ExecutionContext.Capture();
        ExecutionContext.Restore(current);
        if (other.Value != 0 || local.Value != x) return -2;
        ExecutionContext.Restore(changed);
        if (local.Value != 42 || other.Value != 12) return -3;
        ExecutionContext.Restore(original);
        current.Dispose();
        return local.Value ^ (x + 19);
    }

    public static int Suppression(int x)
    {
        var flow = ExecutionContext.SuppressFlow();
        var copy = flow;
        if (flow != copy || !flow.Equals(copy) || !ExecutionContext.IsFlowSuppressed()) return -1;
        var nested = ExecutionContext.SuppressFlow();
        if (flow == nested || ExecutionContext.Capture() != null) return -2;
        nested.Dispose();
        if (!ExecutionContext.IsFlowSuppressed()) return -3;
        flow.Undo();
        if (ExecutionContext.IsFlowSuppressed() || flow != nested) return -4;
        if (flow.GetHashCode() != nested.GetHashCode()) return -5;
        try { copy.Undo(); }
        catch (InvalidOperationException) { x ^= 2; }
        ExecutionContext.SuppressFlow();
        ExecutionContext.RestoreFlow();
        try { ExecutionContext.RestoreFlow(); }
        catch (InvalidOperationException) { x ^= 4; }
        return x;
    }

    public static int Synchronization(int x)
    {
        var previous = SynchronizationContext.Current;
        var first = new SynchronizationContext();
        var second = first.CreateCopy();
        first.OperationStarted();
        SynchronizationContext.SetSynchronizationContext(first);
        if (SynchronizationContext.Current != first || first == second || first.IsWaitNotificationRequired()) return -1;
        SynchronizationContext.SetSynchronizationContext(second);
        first.OperationCompleted();
        if (SynchronizationContext.Current != second) return -2;
        SynchronizationContext.SetSynchronizationContext(previous);
        return x ^ 10;
    }
}
