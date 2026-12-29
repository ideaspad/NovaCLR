using System;

// Each digit records one side effect. The caller also checks that the
// return expression was evaluated before the generated finally blocks.
public static class UsingScopeCases
{
    static int log;
    internal static void Record(int digit) => log = log * 10 + digit;

    sealed class Lease : IDisposable
    {
        readonly int id;

        public Lease(int value)
        {
            id = value;
            Record(id);
        }

        public void Dispose() => Record(id + 5);
    }

    struct Ticket : IDisposable
    {
        public int Id;

        public Ticket(int value)
        {
            Id = value;
            Record(value);
        }

        public void Dispose()
        {
            Id += 5;
            Record(Id);
        }
    }

    static int Work(int x)
    {
        using var first = new Ticket(1);
        if (x < 0) return log;
        using var second = new Ticket(2);
        if (x == 0) return log;
        Record(3);
        return x;
    }

    public static int Values(int x)
    {
        log = 0;
        int result = Work(x);
        return result ^ (log * 100);
    }

    sealed class Payload
    {
        public int Id;
    }

    struct ExplicitTicket : IDisposable
    {
        readonly Payload item;

        public ExplicitTicket(int id)
        {
            item = new Payload { Id = id };
            Record(id);
        }

        // The compiler targets the interface slot, even with a public decoy.
        public void Dispose() => throw new Exception();

        void IDisposable.Dispose()
        {
            GC.Collect();
            Record(item.Id + 5);
        }
    }

    static int Enter(int x)
    {
        using var outer = new Ticket(1);
        using var lease = x == 0 ? null : new Lease(2);
        using var inner = new ExplicitTicket(3);
        GC.Collect();
        if (x < 0) return log * 10;
        Record(4);
        return x;
    }

    public static int Mixed(int x)
    {
        log = 0;
        int result = Enter(x);
        return result ^ log;
    }

    struct Failing : IDisposable
    {
        readonly int mode;

        public Failing(int x)
        {
            mode = x;
            Record(2);
            if (x == 0) throw new ArgumentException();
        }

        public void Dispose()
        {
            Record(4);
            if (mode < 0) throw new InvalidOperationException();
        }
    }

    public static int Unwind(int x)
    {
        log = 0;
        try
        {
            using var first = new Ticket(1);
            using var second = new Failing(x);
            Record(3);
            throw new DivideByZeroException();
        }
        catch (ArgumentException) { return log * 10 + 7; }
        catch (InvalidOperationException) { return log * 10 + 8; }
        catch (DivideByZeroException) { return log * 10 + 9; }
    }

    static int Use<T>(T value) where T : struct, IDisposable
    {
        using var slot = value;
        return log;
    }

    static void Release<T>(ref T value) where T : struct, IDisposable => value.Dispose();

    public static int CopyAndAddress(int x)
    {
        log = 0;
        var ticket = new Ticket(x & 3);
        int result = Use(ticket);
        if (ticket.Id != result) return -1;
        Release(ref ticket);
        return log * 10 + ticket.Id;
    }

    public static int ClosedValue(int x)
    {
        log = 0;
        var ticket = new UsingTicket<int> { Payload = x, Id = x & 3 };
        using (ticket) { Record(ticket.Payload & 3); }
        return log + x;
    }

    public static int LoopExit(int x)
    {
        log = 0;
        for (int i = 1; i <= 3; i++)
        {
            using var ticket = new Ticket(i);
            if (x < 0) break;
            if (x == 0) continue;
            Record(4);
        }
        return log;
    }
}

internal struct UsingTicket<T> : IDisposable
{
    public T Payload;
    public int Id;
    public void Dispose() => UsingScopeCases.Record(Id + 5);
}

public static class VirtualScopeCases
{
    static int log;

    class BaseLease : IDisposable
    {
        public virtual void Dispose() { log = log * 10 + 1; }
    }

    sealed class Child : BaseLease
    {
        public override void Dispose()
        {
            log = log * 10 + 2;
            base.Dispose();
        }
    }

    sealed class Hidden : BaseLease
    {
        public new void Dispose() { log = log * 10 + 3; }
    }

    sealed class Rebound : BaseLease, IDisposable
    {
        void IDisposable.Dispose() { log = log * 10 + 4; }
    }

    static int Inside(int x)
    {
        using BaseLease first = new Child();
        using IDisposable second = x < 0 ? new Hidden() : new Rebound();
        log = 5;
        return x;
    }

    public static int Virtual(int x)
    {
        log = 0;
        int result = Inside(x);
        return result ^ log;
    }
}
