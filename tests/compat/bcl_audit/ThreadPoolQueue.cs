using System;
using System.Threading;
using System.Threading.Tasks;

public static class Entry
{
    private sealed class Listener
    {
        public int Log;
        public void Record(object state)
        {
            GC.Collect();
            Log = Log * 10 + (state == null ? 3 : (int)state);
        }
        public int Read() => Log;
    }

    public static int Single(int x)
    {
        var listener = new Listener();
        var callback = new WaitCallback(listener.Record);
        if (!ThreadPool.QueueUserWorkItem(callback)) return ~x;
        GC.Collect();
        return Task.Run(new Func<int>(listener.Read)).Result == 3 ? x : ~x;
    }

    public static int Order(int x)
    {
        var listener = new Listener();
        var callback = new WaitCallback(listener.Record);
        if (!ThreadPool.QueueUserWorkItem(callback, 1) ||
            !ThreadPool.UnsafeQueueUserWorkItem(callback, 2) ||
            !ThreadPool.QueueUserWorkItem(callback)) return ~x;
        GC.Collect();
        if (listener.Log != 0) return ~x;
        return Task.Run(new Func<int>(listener.Read)).Result == 123 ? x : ~x;
    }

    public static int Null(int x)
    {
        try { ThreadPool.QueueUserWorkItem(null, x); }
        catch (ArgumentNullException) { return x; }
        return ~x;
    }

    public static int NullName(int x)
    {
        try { ThreadPool.QueueUserWorkItem(null); }
        catch (ArgumentNullException e) { return e.ParamName == "callBack" ? x : ~x; }
        return ~x;
    }

    private sealed class FlowListener
    {
        public AsyncLocal<int> Local;
        public int Log;
        public void Record(object state)
        {
            GC.Collect();
            Log = Log * 10 + Local.Value;
            Local.Value = 9;
        }
        public int Read() => Log;
    }

    public static int Flow(int x)
    {
        var listener = new FlowListener();
        listener.Local = new AsyncLocal<int>();
        var callback = new WaitCallback(listener.Record);
        listener.Local.Value = 4;
        if (!ThreadPool.QueueUserWorkItem(callback)) return ~x;
        listener.Local.Value = 5;
        if (!ThreadPool.UnsafeQueueUserWorkItem(callback, null)) return ~x;
        var suppression = ExecutionContext.SuppressFlow();
        bool posted = ThreadPool.QueueUserWorkItem(callback);
        suppression.Undo();
        if (!posted || !ThreadPool.QueueUserWorkItem(callback)) return ~x;
        listener.Local.Value = 6;
        GC.Collect();
        return Task.Run(new Func<int>(listener.Read)).Result == 4005 && listener.Local.Value == 6 ? x : ~x;
    }

    private sealed class IsolationListener
    {
        public AsyncLocal<int> Local;
        public int Log;
        public void ThrowAndCatch(object state)
        {
            GC.Collect();
            int seen = Local.Value;
            Local.Value = 9;
            try
            {
                if ((int)state == 1) throw new InvalidOperationException();
            }
            catch (InvalidOperationException)
            {
                Log = Log * 100 + seen * 10 + (int)state;
            }
        }
        public void Observe(object state)
        {
            GC.Collect();
            Log = Log * 100 + Local.Value * 10 + (state == null ? 3 : (int)state);
        }
        public int Read() => Log;
    }

    public static int Isolate(int x)
    {
        var listener = new IsolationListener();
        listener.Local = new AsyncLocal<int>();
        listener.Local.Value = 4;
        if (!ThreadPool.QueueUserWorkItem(new WaitCallback(listener.ThrowAndCatch), 1)) return ~x;
        bool unsafeNull = false;
        try { ThreadPool.UnsafeQueueUserWorkItem(null, x); }
        catch (ArgumentNullException e) { unsafeNull = e.ParamName == "callBack"; }
        if (!unsafeNull) return ~x;
        var observe = new WaitCallback(listener.Observe);
        if (!ThreadPool.QueueUserWorkItem(observe, 2) ||
            !ThreadPool.UnsafeQueueUserWorkItem(observe, null)) return ~x;
        listener.Local.Value = 6;
        GC.Collect();
        if (listener.Log != 0) return ~x;
        return Task.Run(new Func<int>(listener.Read)).Result == 414203 && listener.Local.Value == 6 ? x : ~x;
    }

    private sealed class NestedListener
    {
        public int Log;
        public void First(object state)
        {
            GC.Collect();
            Log = Log * 10 + (int)state;
            if (!ThreadPool.QueueUserWorkItem(new WaitCallback(Record), 3)) throw new InvalidOperationException();
        }
        public void Record(object state)
        {
            GC.Collect();
            Log = Log * 10 + (int)state;
        }
        public int Read() => Log;
    }

    public static int Nested(int x)
    {
        var listener = new NestedListener();
        var record = new WaitCallback(listener.Record);
        if (!ThreadPool.QueueUserWorkItem(new WaitCallback(listener.First), 1) ||
            !ThreadPool.QueueUserWorkItem(record, 2)) return ~x;
        GC.Collect();
        if (listener.Log != 0) return ~x;
        if (Task.Run(new Func<int>(listener.Read)).Result != 12) return ~x;
        return Task.Run(new Func<int>(listener.Read)).Result == 123 ? x : ~x;
    }

    private sealed class Receiver
    {
        public int Left;
        public void Combine(object state)
        {
            GC.Collect();
            count = Left + ((Receiver)state).Left;
        }
    }

    private static void Publish(int x)
    {
        var left = new Receiver { Left = x };
        var right = new Receiver { Left = 3 };
        if (!ThreadPool.QueueUserWorkItem(new WaitCallback(left.Combine), right)) throw new Exception();
    }

    public static int Orphan(int x)
    {
        count = 0;
        Publish(x);
        GC.Collect();
        return count == 0 ? x : ~x;
    }

    private static int count;
    private static void Add(object state)
    {
        GC.Collect();
        count += (int)state;
    }
    private static int ReadCount() => count;

    public static int Drain(int x)
    {
        count = 0;
        if (!ThreadPool.QueueUserWorkItem(new WaitCallback(Add), x)) return ~x;
        GC.Collect();
        return count == 0 ? x : ~x;
    }

    public static int Wrap(int x)
    {
        var callback = new WaitCallback(Add);
        count = 0;
        for (int n = 0; n < 20; n++)
            if (!ThreadPool.QueueUserWorkItem(callback, 1)) return ~x;
        if (Task.Run(new Func<int>(ReadCount)).Result != 20) return ~x;
        for (int n = 0; n < 20; n++)
            if (!ThreadPool.QueueUserWorkItem(callback, 1)) return ~x;
        GC.Collect();
        return Task.Run(new Func<int>(ReadCount)).Result == 40 ? x : ~x;
    }

    public static int Total(int x) => count;

    private static void Fail(object state) => throw new InvalidOperationException();

    public static int Fault(int x)
    {
        ThreadPool.QueueUserWorkItem(new WaitCallback(Fail));
        return x;
    }

    public static int FaultIsolated(int x)
    {
        count = 0;
        var add = new WaitCallback(Add);
        if (!ThreadPool.QueueUserWorkItem(add, 10) ||
            !ThreadPool.QueueUserWorkItem(new WaitCallback(Fail)) ||
            !ThreadPool.QueueUserWorkItem(add, 30)) return ~x;
        try
        {
            return Task.Run(new Func<int>(ReadCount)).Result;
        }
        catch (InvalidOperationException)
        {
            return ~x;
        }
    }

    public static int Fill(int x)
    {
        var callback = new WaitCallback(Add);
        count = 0;
        for (int n = 0; n < x; n++)
            if (!ThreadPool.QueueUserWorkItem(callback, 1)) return ~x;
        GC.Collect();
        return count == 0 ? x : ~x;
    }

    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        var listener = new Listener();
        using var done = new AutoResetEvent(false);
        WaitCallback callback = state => { listener.Record(state); done.Set(); };
        if (!ThreadPool.QueueUserWorkItem(callback, 1) || !done.WaitOne(5000) ||
            !ThreadPool.UnsafeQueueUserWorkItem(callback, 2) || !done.WaitOne(5000) ||
            !ThreadPool.QueueUserWorkItem(callback) || !done.WaitOne(5000) ||
            listener.Log != 123 || Null(9) != 9 || NullName(9) != 9) throw new Exception();
        var flow = new FlowListener { Local = new AsyncLocal<int>() };
        WaitCallback report = state => { flow.Record(state); done.Set(); };
        flow.Local.Value = 4;
        if (!ThreadPool.QueueUserWorkItem(report) || !done.WaitOne(5000)) throw new Exception();
        flow.Local.Value = 5;
        if (!ThreadPool.UnsafeQueueUserWorkItem(report, null) || !done.WaitOne(5000)) throw new Exception();
        using (ExecutionContext.SuppressFlow())
            if (!ThreadPool.QueueUserWorkItem(report) || !done.WaitOne(5000)) throw new Exception();
        if (!ThreadPool.QueueUserWorkItem(report) || !done.WaitOne(5000) ||
            flow.Log != 4005 || flow.Local.Value != 5) throw new Exception();
        var iso = new IsolationListener { Local = new AsyncLocal<int>() };
        WaitCallback isoThrow = state => { iso.ThrowAndCatch(state); done.Set(); };
        WaitCallback isoObs = state => { iso.Observe(state); done.Set(); };
        iso.Local.Value = 4;
        if (!ThreadPool.QueueUserWorkItem(isoThrow, 1) || !done.WaitOne(5000)) throw new Exception();
        bool unsafeNull = false;
        try { ThreadPool.UnsafeQueueUserWorkItem(null, 9); }
        catch (ArgumentNullException e) { unsafeNull = e.ParamName == "callBack"; }
        if (!unsafeNull || !ThreadPool.QueueUserWorkItem(isoObs, 2) || !done.WaitOne(5000) ||
            !ThreadPool.UnsafeQueueUserWorkItem(isoObs, null) || !done.WaitOne(5000) ||
            iso.Log != 414203 || iso.Local.Value != 4) throw new Exception();
        count = 0;
        WaitCallback addSignal = state => { Add(state); done.Set(); };
        for (int n = 0; n < 40; n++)
            if (!ThreadPool.QueueUserWorkItem(addSignal, 1) || !done.WaitOne(5000)) throw new Exception();
        if (count != 40) throw new Exception();
        Console.WriteLine("PASS callback, state, null callback, context flow, exception isolation and ordered handshake");
    }
}
