using System;
using System.Threading;

public static class ContextLockCases
{
    private sealed class Receiver
    {
        public int Score;
        public int Id;

        public void Inner(object value)
        {
            if (SynchronizationContext.Current == null) throw new ArgumentException();
            if (Thread.CurrentThread.ManagedThreadId != Id) throw new InvalidOperationException();
            var gate = new Lock();
            using (gate.EnterScope())
            {
                GC.Collect();
                Score += (int)value;
            }
        }

        public void Outer(object value)
        {
            var current = SynchronizationContext.Current;
            var gate = new Lock();
            lock (gate)
            {
                current.Send(Inner, value);
                if (!gate.IsHeldByCurrentThread) throw new ArgumentException();
                Score ^= 11;
            }
        }

        public void Fail(object value)
        {
            var gate = new Lock();
            try
            {
                lock (gate)
                {
                    Score = (int)value;
                    throw new InvalidOperationException("synchronous");
                }
            }
            finally
            {
                if (!gate.IsHeldByCurrentThread) Score ^= 67;
            }
        }
    }

    public static int Send(int x)
    {
        var receiver = new Receiver { Id = Thread.CurrentThread.ManagedThreadId };
        var previous = SynchronizationContext.Current;
        var current = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(current);
        try
        {
            current.OperationStarted();
            current.Send(receiver.Outer, x);
            current.OperationCompleted();
            return receiver.Score;
        }
        finally { SynchronizationContext.SetSynchronizationContext(previous); }
    }

    public static int Failure(int x)
    {
        var receiver = new Receiver();
        var previous = SynchronizationContext.Current;
        var current = new SynchronizationContext();
        SynchronizationContext.SetSynchronizationContext(current);
        int result = 0;
        try { current.Send(receiver.Fail, x); }
        catch (InvalidOperationException e)
        {
            if (SynchronizationContext.Current == current) result ^= e.Message.Length;
        }
        finally { SynchronizationContext.SetSynchronizationContext(previous); }
        return result ^ receiver.Score;
    }

    public static int RunAndRestore(int x)
    {
        var receiver = new Receiver { Id = Thread.CurrentThread.ManagedThreadId };
        var original = SynchronizationContext.Current;
        var first = new SynchronizationContext();
        var second = first.CreateCopy();
        SynchronizationContext.SetSynchronizationContext(first);
        try
        {
            var captured = ExecutionContext.Capture();
            SynchronizationContext.SetSynchronizationContext(second);
            ExecutionContext.Run(captured, receiver.Outer, x);
            if (SynchronizationContext.Current != second) return -1;
            return receiver.Score;
        }
        finally { SynchronizationContext.SetSynchronizationContext(original); }
    }
}
