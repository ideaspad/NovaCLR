using System;
using System.Threading;

public static class ThreadProbe
{
    sealed class Holder
    {
        public Thread Owner;
        public int Id;

        public Holder(Thread owner)
        {
            Owner = owner;
            Id = owner.ManagedThreadId;
        }
    }

    [ThreadStatic] static Thread local;
    [ThreadStatic] static int visits;
    static Thread host;
    static Thread worker;
    static Holder saved;
    static Holder previous;
    static int hostId;
    static int workerId;

    static Thread Forward(Thread input, int depth)
    {
        if (depth == 0)
        {
            GC.Collect();
            return input;
        }
        return Forward(input, depth - 1);
    }

    static int Inspect(Thread value, int expected)
    {
        if (value == null) return 0;
        Thread actual = Forward(value, 2);
        int result = ReferenceEquals(actual, value) ? 1 : 0;
        if (actual.IsAlive) result |= 2;
        if (actual.Join(0)) result |= 4;
        if (actual == Thread.CurrentThread) result |= 8;
        if (actual.ManagedThreadId == expected && expected > 0) result |= 16;
        if (actual.ManagedThreadId == Environment.CurrentManagedThreadId) result |= 32;
        return result;
    }

    // This owner never accesses a [ThreadStatic] field. Its presence
    // must be tracked independently of the ordinary per-thread slots.
    public static int Publish(int mode)
    {
        if (mode > 0)
        {
            worker = Thread.CurrentThread;
            workerId = worker.ManagedThreadId;
        }
        if (mode < 0) worker = null;
        return Inspect(worker, workerId);
    }

    public static int Independent(int unused)
    {
        if (worker == null || host == null) return 0;
        Monitor.Enter(host);
        try
        {
            if (Monitor.IsEntered(worker)) return -1;
            Monitor.Enter(worker);
            try
            {
                if (!Monitor.IsEntered(host) || !Monitor.IsEntered(worker)) return -2;
            }
            finally
            {
                Monitor.Exit(worker);
            }
            if (Monitor.IsEntered(worker) || !Monitor.IsEntered(host)) return -3;
            return 1;
        }
        finally
        {
            Monitor.Exit(host);
        }
    }

    public static int Visit(int role)
    {
        Thread current = Thread.CurrentThread;
        int id = Environment.CurrentManagedThreadId;
        if (local == null)
        {
            if (visits != 0) return -1;
            local = current;
        }
        if (role == 0)
        {
            host = current;
            hostId = id;
        }
        else if (role == 1)
        {
            previous = saved;
            saved = new Holder(current);
            worker = current;
            workerId = id;
        }
        return ++visits * 100 + Inspect(local, id);
    }

    public static int Query(int which)
    {
        if (which == 0) return Inspect(host, hostId);
        if (which == 1) return Inspect(worker, workerId);
        if (which == 2) return Inspect(local, Environment.CurrentManagedThreadId);
        Holder holder = which == 3 ? saved : previous;
        if (holder == null) return 0;
        return Inspect(holder.Owner, holder.Id);
    }

    public static int Recurse(int depth)
    {
        Thread current = Thread.CurrentThread;
        return Inspect(Forward(current, depth & 7), current.ManagedThreadId);
    }

    public static int State(int key)
    {
        if (key < 0) local = null;
        else if (key != 0) local = Thread.CurrentThread;
        return Inspect(local, Environment.CurrentManagedThreadId);
    }

    public static int Retain(int key)
    {
        if (key > 0) saved = new Holder(Thread.CurrentThread);
        else if (key < 0 && saved != null) saved.Owner = null;
        return Query(3);
    }

    public static int Mark(int key)
    {
        if (key == 1) host = Thread.CurrentThread;
        else if (key == int.MinValue) host = null;
        return host == null ? 0 : Inspect(host, Environment.CurrentManagedThreadId);
    }

    public static int Clear(int unused)
    {
        host = null;
        worker = null;
        local = null;
        if (saved != null) saved.Owner = null;
        if (previous != null) previous.Owner = null;
        GC.Collect();
        return Query(0) + Query(1) + Query(2) + Query(3) + Query(4);
    }

    public static int Synchronized(int key)
    {
        Thread current = Thread.CurrentThread;
        Monitor.Enter(current);
        try
        {
            Thread alias = Forward(current, key & 3);
            if (!Monitor.IsEntered(alias) || !Monitor.TryEnter(alias, 0)) return -1;
            try
            {
                if (Monitor.Wait(current, 0)) return -2;
                Monitor.Pulse(alias);
                if ((key & 1) != 0) throw new InvalidOperationException();
            }
            catch (InvalidOperationException)
            {
                if (!Monitor.IsEntered(current)) return -3;
            }
            finally
            {
                Monitor.Exit(alias);
            }
            if (!Monitor.IsEntered(current)) return -4;
        }
        finally
        {
            Monitor.Exit(current);
        }
        return Monitor.IsEntered(current) ? -5 : 1;
    }

    public static int RetiredJoin(int timeout) => worker.Join(timeout) ? 1 : 0;

    public static int Blocking(int timeout) => Thread.CurrentThread.Join(timeout) ? 1 : 0;

    public static int Fault(int key)
    {
        if (key == 1) host = Thread.CurrentThread;
        if (key == 2) throw new InvalidOperationException();
        if (key == 3) host = null;
        return Mark(0);
    }

    public static int Invalid(int key)
    {
        try
        {
            return Forward(Thread.CurrentThread, key & 1).Join(-2) ? -1 : -2;
        }
        catch (ArgumentOutOfRangeException)
        {
            return 1;
        }
    }

    public static int NullTarget(int key)
    {
        try
        {
            return Forward(null, key & 1).ManagedThreadId;
        }
        catch (NullReferenceException)
        {
            return 1;
        }
    }

    static void Assign(ref Thread value) => value = Thread.CurrentThread;

    public static int Address(int key)
    {
        Assign(ref host);
        return Mark(0);
    }

    static int Other(SemaphoreSlim value) => value.CurrentCount;

    public static int OtherArgument(int key) => Other(new SemaphoreSlim(1));
}
