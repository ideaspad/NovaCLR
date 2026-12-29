using System;
using System.Threading;

public static class Entry
{
    public static int NoneAndDefault(int x)
    {
        var none = CancellationToken.None;
        CancellationToken def = default;
        var falseTok = new CancellationToken(false);
        var trueTok = new CancellationToken(true);
        if (none.CanBeCanceled || none.IsCancellationRequested) return ~x;
        if (def.CanBeCanceled || def.IsCancellationRequested) return ~x;
        if (falseTok.CanBeCanceled || falseTok.IsCancellationRequested) return ~x;
        if (!trueTok.CanBeCanceled || !trueTok.IsCancellationRequested) return ~x;
        if (!(none == def) || !(none == falseTok) || none != def || !none.Equals(falseTok)) return ~x;
        if (none == trueTok || !(none != trueTok) || none.Equals(trueTok)) return ~x;
        if (!(trueTok == new CancellationToken(true))) return ~x;
        none.ThrowIfCancellationRequested();
        falseTok.ThrowIfCancellationRequested();
        return x;
    }

    public static int SourceLifecycle(int x)
    {
        using var cts = new CancellationTokenSource();
        var token = cts.Token;
        var same = cts.Token;
        if (cts.IsCancellationRequested || token.IsCancellationRequested || !token.CanBeCanceled) return ~x;
        if (!(token == same) || token != same || token == CancellationToken.None) return ~x;
        token.ThrowIfCancellationRequested();
        cts.Cancel();
        if (!cts.IsCancellationRequested || !token.IsCancellationRequested) return ~x;
        // Cancel idempotency
        cts.Cancel();
        cts.Cancel(true);
        if (!cts.IsCancellationRequested || !token.IsCancellationRequested) return ~x;
        return x;
    }

    public static int ThrowAndTokenIdentity(int x)
    {
        using var cts = new CancellationTokenSource();
        var token = cts.Token;
        cts.Cancel();
        try
        {
            token.ThrowIfCancellationRequested();
            return ~x;
        }
        catch (OperationCanceledException ex)
        {
            if (ex.CancellationToken != token) return ~x;
            if (ex.HResult != unchecked((int)0x8013153B)) return ~x;
            if (ex.Message != "The operation was canceled.") return ~x;
        }
        var precanceled = new CancellationToken(true);
        try
        {
            precanceled.ThrowIfCancellationRequested();
            return ~x;
        }
        catch (OperationCanceledException ex)
        {
            if (ex.CancellationToken != precanceled || ex.CancellationToken == token) return ~x;
            if (ex.HResult != unchecked((int)0x8013153B)) return ~x;
        }
        return x;
    }

    public static int ExceptionConstructors(int x)
    {
        using var cts = new CancellationTokenSource();
        var token = cts.Token;
        var inner = new InvalidOperationException("cause");

        var e0 = new OperationCanceledException();
        var e1 = new OperationCanceledException("m1");
        var e2 = new OperationCanceledException("m2", inner);
        var e3 = new OperationCanceledException(token);
        var e4 = new OperationCanceledException("m4", token);
        var e5 = new OperationCanceledException("m5", inner, token);
        var eNull = new OperationCanceledException((string)null, token);

        if (e0.CancellationToken != CancellationToken.None || e0.HResult != unchecked((int)0x8013153B)) return ~x;
        if (e0.Message != "The operation was canceled.") return ~x;
        if (e1.Message != "m1" || e1.CancellationToken != CancellationToken.None || e1.HResult != unchecked((int)0x8013153B)) return ~x;
        if (e2.Message != "m2" || e2.InnerException != inner || e2.HResult != unchecked((int)0x8013153B)) return ~x;
        if (e3.CancellationToken != token || e3.Message != "The operation was canceled." || e3.HResult != unchecked((int)0x8013153B)) return ~x;
        if (e4.CancellationToken != token || e4.Message != "m4" || e4.HResult != unchecked((int)0x8013153B)) return ~x;
        if (e5.CancellationToken != token || e5.Message != "m5" || e5.InnerException != inner || e5.HResult != unchecked((int)0x8013153B)) return ~x;
        if (eNull.CancellationToken != token || eNull.Message != "The operation was canceled.") return ~x;
        return x;
    }

    public static int DisposeAndPostDispose(int x)
    {
        var cts = new CancellationTokenSource();
        var token = cts.Token;
        cts.Dispose();
        // Idempotent second Dispose
        cts.Dispose();
        if (cts.IsCancellationRequested || token.IsCancellationRequested || !token.CanBeCanceled) return ~x;

        int caught = 0;
        try { _ = cts.Token; }
        catch (ObjectDisposedException ex)
        {
            if (ex.HResult == unchecked((int)0x80131622) && ex.ObjectName == "" &&
                ex.Message == "The CancellationTokenSource has been disposed.") caught |= 1;
        }
        try { cts.Cancel(); }
        catch (ObjectDisposedException ex)
        {
            if (ex.HResult == unchecked((int)0x80131622) &&
                ex.Message == "The CancellationTokenSource has been disposed.") caught |= 2;
        }
        try { cts.Cancel(true); }
        catch (ObjectDisposedException) { caught |= 4; }
        try { cts.TryReset(); }
        catch (ObjectDisposedException) { caught |= 8; }

        // Token obtained before Dispose after Cancel still reports canceled
        var canceled = new CancellationTokenSource();
        var canceledTok = canceled.Token;
        canceled.Cancel();
        canceled.Dispose();
        if (!canceled.IsCancellationRequested || !canceledTok.IsCancellationRequested) return ~x;
        try { canceledTok.ThrowIfCancellationRequested(); }
        catch (OperationCanceledException ex) { if (ex.CancellationToken == canceledTok) caught |= 16; }
        return caught == 31 ? x : ~x;
    }

    public static int TryResetBehavior(int x)
    {
        using var cts = new CancellationTokenSource();
        var col = new Collector();
        var old = cts.Token.Register(new Action(col.OnAction));
        if (!cts.TryReset() || cts.IsCancellationRequested || old.Unregister()) return ~x;
        cts.Token.Register(new Action<object>(col.OnState), 5);
        cts.Cancel();
        if (cts.TryReset() || !cts.IsCancellationRequested || col.Log != 5) return ~x;
        return x;
    }

    private sealed class Collector
    {
        public int Log;
        public void OnAction()
        {
            GC.Collect();
            using var inner = new CancellationTokenSource();
            inner.Cancel();
            bool ok = !CancellationToken.None.CanBeCanceled && inner.IsCancellationRequested &&
                      new CancellationToken(true).IsCancellationRequested;
            Log = Log * 10 + (ok ? 1 : 9);
        }
        public void OnState(object state)
        {
            GC.Collect();
            Log = Log * 10 + (int)state;
        }
        public void OnThrow() => throw new InvalidOperationException("cb");
    }

    public static int RegisterCallbacks(int x)
    {
        using var cts = new CancellationTokenSource();
        var col = new Collector();
        var r1 = cts.Token.Register(new Action(col.OnAction));
        var r2 = cts.Token.Register(new Action<object>(col.OnState), 2);
        var r3 = cts.Token.UnsafeRegister(new Action<object>(col.OnState), 3);
        var rNone = CancellationToken.None.Register(new Action(col.OnAction));
        if (rNone.Token.CanBeCanceled || r1.Token != cts.Token || r2.Token != cts.Token) return ~x;
        if (r1 == r2 || !(r1 != r2) || !r1.Equals(r1) || r1.GetHashCode() != r1.GetHashCode()) return ~x;
        GC.Collect();
        // LIFO order: 3, 2, 1 (with GC + reentrant CoreLib CTS inside OnAction)
        cts.Cancel();
        if (col.Log != 321) return ~x;
        // Immediate invocation when already canceled
        var rImm = cts.Token.Register(new Action<object>(col.OnState), 4);
        if (col.Log != 3214 || rImm.Token.CanBeCanceled || rImm.Unregister()) return ~x;
        // Null callback throws ArgumentNullException with ParamName == "callback"
        bool nullThrown = false;
        try { cts.Token.Register((Action)null); }
        catch (ArgumentNullException ex) { nullThrown = ex.ParamName == "callback"; }
        if (!nullThrown) return ~x;
        // Register + Unregister + DisposeAsync
        using var cts2 = new CancellationTokenSource();
        var col2 = new Collector();
        var reg = cts2.Token.Register(new Action<object>(col2.OnState), 5);
        var copy = reg;
        if (reg != copy || !reg.Unregister() || copy.Unregister()) return ~x;
        var reg2 = cts2.Token.Register(new Action<object>(col2.OnState), 8);
        if (!reg2.DisposeAsync().IsCompleted || reg2.Unregister()) return ~x;
        cts2.Token.Register(new Action<object>(col2.OnState), 6);
        cts2.Cancel();
        if (col2.Log != 6) return ~x;
        r1.Dispose();
        r2.Dispose();
        r3.Dispose();
        return x;
    }

    public static int CallbackExceptions(int x)
    {
        var col = new Collector();
        using var ctsAll = new CancellationTokenSource();
        ctsAll.Token.Register(new Action<object>(col.OnState), 1);
        ctsAll.Token.Register(new Action(col.OnThrow));
        int agg = 0;
        try { ctsAll.Cancel(); }
        catch (AggregateException ex) { agg = ex.InnerExceptions.Count; }
        if (agg != 1 || col.Log != 1) return ~x;

        var colFirst = new Collector();
        using var ctsFirst = new CancellationTokenSource();
        ctsFirst.Token.Register(new Action<object>(colFirst.OnState), 7);
        ctsFirst.Token.Register(new Action(colFirst.OnThrow));
        bool caughtFirst = false;
        try { ctsFirst.Cancel(true); }
        catch (InvalidOperationException) { caughtFirst = true; }
        if (!caughtFirst || colFirst.Log != 0) return ~x;
        return x;
    }

    public static int LinkedSources(int x)
    {
        var col = new Collector();
        using var p1 = new CancellationTokenSource();
        using var p2 = new CancellationTokenSource();
        p1.Token.Register(new Action<object>(col.OnState), 1);
        using var l1 = CancellationTokenSource.CreateLinkedTokenSource(p1.Token);
        using var l2 = CancellationTokenSource.CreateLinkedTokenSource(p1.Token, p2.Token);
        var early = CancellationTokenSource.CreateLinkedTokenSource(p1.Token);
        early.Dispose();
        l1.Token.Register(new Action<object>(col.OnState), 2);
        l2.Token.Register(new Action<object>(col.OnState), 3);
        p1.Token.Register(new Action<object>(col.OnState), 4);
        GC.Collect();
        p1.Cancel();
        if (!l1.IsCancellationRequested || !l2.IsCancellationRequested ||
            p2.IsCancellationRequested || early.IsCancellationRequested) return ~x;
        if (col.Log != 4321) return ~x;
        return x;
    }

    public static int HashAndIdentity(int x)
    {
        var none = CancellationToken.None;
        var def = default(CancellationToken);
        var canceled = new CancellationToken(true);
        using var cts1 = new CancellationTokenSource();
        using var cts2 = new CancellationTokenSource();
        var t1 = cts1.Token;
        var t2 = cts2.Token;
        if (none.GetHashCode() == 0 || none.GetHashCode() != def.GetHashCode()) return ~x;
        if (canceled.GetHashCode() == 0 || canceled.GetHashCode() == none.GetHashCode()) return ~x;
        if (t1.GetHashCode() == 0 || t1.GetHashCode() != cts1.Token.GetHashCode()) return ~x;
        if (t1 == t2 || !(t1 != t2)) return ~x;
        return x;
    }

    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] tests = [
            NoneAndDefault, SourceLifecycle, ThrowAndTokenIdentity, ExceptionConstructors,
            DisposeAndPostDispose, TryResetBehavior, RegisterCallbacks, CallbackExceptions,
            LinkedSources, HashAndIdentity
        ];
        string[] names = [
            nameof(NoneAndDefault), nameof(SourceLifecycle), nameof(ThrowAndTokenIdentity),
            nameof(ExceptionConstructors), nameof(DisposeAndPostDispose), nameof(TryResetBehavior),
            nameof(RegisterCallbacks), nameof(CallbackExceptions), nameof(LinkedSources),
            nameof(HashAndIdentity)
        ];
        for (int i = 0; i < tests.Length; i++)
        {
            var results = Array.ConvertAll(inputs, tests[i]);
            Console.WriteLine("Entry\t" + names[i] + "\t" + string.Join("\t", results));
        }
    }
}
