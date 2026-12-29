using System;
using System.Threading.Tasks;

public static class GenericAsync
{
    const long Key = 0x79A83412C6F4E007L;
    static int count;
    static long Word(int x) => Key ^ (uint)x ^ ((long)x << 32);

    static async Task<T> Hold<T>(T value, Task gate)
    {
        try
        {
            await gate;
            GC.Collect();
            return value;
        }
        finally { count++; }
    }

    static async ValueTask<T> Carry<T>(Task<int> gate, T value)
    {
        await gate;
        GC.Collect();
        return value;
    }

    static async Task<T> Read<T>(Task<T> work)
    {
        T value = await work;
        GC.Collect();
        return value;
    }

    public static int I32(int x)
    {
        var gate = new TaskCompletionSource<int>();
        var work = Hold(x, gate.Task);
        if (work.IsCompleted) return -101;
        GC.Collect();
        gate.SetResult(0);
        return work.GetAwaiter().GetResult() == x ? x + 101 : -102;
    }

    public static int I64(int x)
    {
        var gate = new TaskCompletionSource<int>();
        var work = Hold(Word(x), gate.Task);
        if (work.IsCompleted) return -103;
        GC.Collect();
        gate.SetResult(0);
        return work.GetAwaiter().GetResult() == Word(x) ? x + 103 : -104;
    }

    public static int Both(int x)
    {
        count = 0;
        var left = new TaskCompletionSource<int>();
        var right = new TaskCompletionSource<int>();
        var a = Hold(x, left.Task);
        var b = Hold(Word(x), right.Task);
        if (a.IsCompleted || b.IsCompleted || count != 0) return -105;
        GC.Collect();
        right.SetResult(x);
        if (a.IsCompleted || !b.IsCompletedSuccessfully || b.Result != Word(x) || count != 1) return -106;
        GC.Collect();
        left.SetResult(~x);
        if (!a.IsCompletedSuccessfully || a.Result != x || b.Result != Word(x) || count != 2) return -107;
        var inline = Hold(~Word(x), left.Task);
        return inline.IsCompletedSuccessfully && inline.Result == ~Word(x) && count == 3 ? x + 107 : -108;
    }

    public static int Value(int x)
    {
        var left = new TaskCompletionSource<int>();
        var right = new TaskCompletionSource<int>();
        var a = Carry(left.Task, Word(x));
        var b = Carry(right.Task, x);
        if (a.IsCompleted || b.IsCompleted) return -109;
        right.SetResult(~x);
        if (a.IsCompleted || b.GetAwaiter().GetResult() != x) return -110;
        GC.Collect();
        left.SetResult(x);
        return a.GetAwaiter().GetResult() == Word(x) ? x + 109 : -111;
    }

    public static int Fault(int x)
    {
        count = 0;
        var gate = new TaskCompletionSource<int>();
        var error = new InvalidOperationException("generic");
        var value = Hold(Word(x), gate.Task);
        gate.SetException(error);
        GC.Collect();
        if (count != 1 || !value.IsFaulted) return -112;
        try { return value.GetAwaiter().GetResult() == 0 ? -113 : -114; }
        catch (InvalidOperationException ex) { return ex == error ? x + 113 : -115; }
    }

    public static int ClosedInput(int x)
    {
        var gate = new TaskCompletionSource<long>();
        var value = Read(gate.Task);
        if (value.IsCompleted) return -116;
        GC.Collect();
        gate.SetResult(Word(x));
        return value.GetAwaiter().GetResult() == Word(x) ? x + 127 : -117;
    }

    static TaskCompletionSource<int> first;
    static TaskCompletionSource<long> second;
    static TaskCompletionSource<int> next;
    static TaskCompletionSource<int> last;
    static ValueTask<int> narrow;
    static ValueTask<long> wide;

    static async ValueTask<T> Recover<T>(Task<T> work, T fallback, Task<int> gate)
    {
        try
        {
            T value = await work;
            GC.Collect();
            int flag = await gate;
            return flag > 0 ? value : fallback;
        }
        catch (InvalidOperationException fault)
        {
            int flag = await gate;
            GC.Collect();
            if (flag < 0 || fault.Message.Length != 7) throw;
            return fallback;
        }
        finally { count++; }
    }

    public static int Rethrow(int x)
    {
        count = 0;
        var source = new TaskCompletionSource<long>();
        var gate = new TaskCompletionSource<int>();
        var fault = new InvalidOperationException("generic");
        var work = Recover(source.Task, Word(x), gate.Task);
        source.SetException(fault);
        GC.Collect();
        if (work.IsCompleted || count != 0) return -118;
        gate.SetResult(-1);
        if (!work.IsFaulted || count != 1) return -119;
        try { return work.GetAwaiter().GetResult() == 0 ? -120 : -121; }
        catch (InvalidOperationException ex) { return ex == fault ? x + 131 : -122; }
    }

    public static int Start(int x)
    {
        if (x == 0)
        {
            count = 0;
            first = new TaskCompletionSource<int>();
            second = new TaskCompletionSource<long>();
            next = new TaskCompletionSource<int>();
            last = new TaskCompletionSource<int>();
            narrow = Recover(first.Task, 731, next.Task);
            wide = Recover(second.Task, ~Key, last.Task);
        }
        GC.Collect();
        return !narrow.IsCompleted && !wide.IsCompleted && count == 0 ? x + 137 : -123;
    }

    public static int Complete(int x)
    {
        if (x == 0)
        {
            second.SetResult(Key);
            first.SetException(new InvalidOperationException("generic"));
        }
        GC.Collect();
        return !narrow.IsCompleted && !wide.IsCompleted && count == 0 ? x + 139 : -124;
    }

    public static int Release(int x)
    {
        if (x == 0)
        {
            next.SetResult(0);
            GC.Collect();
            if (count != 1 || !narrow.IsCompletedSuccessfully || wide.IsCompleted) return -125;
            last.SetResult(1);
        }
        return narrow.IsCompletedSuccessfully && wide.IsCompletedSuccessfully && count == 2 ? x + 149 : -126;
    }

    public static int Recall(int x)
    {
        GC.Collect();
        return narrow.Result == 731 && wide.Result == Key && count == 2 ? x + 151 : -127;
    }

    public static int Cancel(int x)
    {
        count = 0;
        var source = new TaskCompletionSource<int>();
        var value = Hold(Word(x), source.Task);
        source.SetCanceled(new System.Threading.CancellationToken(true));
        GC.Collect();
        if (!value.IsCanceled || value.IsFaulted || count != 1) return -128;
        try { return value.GetAwaiter().GetResult() == 0 ? -129 : -130; }
        catch (OperationCanceledException ex) { return ex.CancellationToken.IsCancellationRequested ? x + 157 : -131; }
    }

    public static int PostFault(int x)
    {
        if (x == 0)
        {
            count = 0;
            var source = new TaskCompletionSource<long>();
            var gate = new TaskCompletionSource<int>();
            wide = Recover(source.Task, ~Key, gate.Task);
            source.SetException(new InvalidOperationException("generic"));
            if (wide.IsCompleted || count != 0) return -132;
            gate.SetResult(-1);
        }
        GC.Collect();
        return wide.IsFaulted && count == 1 ? x + 163 : -133;
    }

    public static int RecallFault(int x)
    {
        GC.Collect();
        try { return wide.GetAwaiter().GetResult() == 0 ? -134 : -135; }
        catch (InvalidOperationException fault)
        {
            return fault.Message.Length == 7 && count == 1 ? x + 167 : -136;
        }
    }
}
