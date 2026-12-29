using System;
using System.Threading;
using System.Threading.Tasks;

public static class Boundary
{
    public static int ThreadId(int depth)
    {
        int id = Environment.CurrentManagedThreadId;
        if (depth <= 0) return id;
        return id == ThreadId(depth - 1) ? id : 0;
    }

    public static int Fault(int value)
    {
        if (value < 0) throw new InvalidOperationException();
        return value;
    }

    // Neither a ThreadLocal<int> nor an AsyncLocal<long> can be projected
    // onto the supported AsyncLocal<int> state-machine field.
    private static async Task<int> ThreadSpill(int seed)
    {
        var item = new ThreadLocal<int>();
        item.Value = seed;
        await Task.Yield();
        return item.Value;
    }

    private static async Task<int> WideSpill(int seed)
    {
        var item = new AsyncLocal<long>();
        item.Value = (long)seed << 32;
        await Task.Yield();
        return unchecked((int)(item.Value >> 32));
    }

    public static int ThreadLocalSpill(int seed) => ThreadSpill(seed).GetAwaiter().GetResult();
    public static int WideLocalSpill(int seed) => WideSpill(seed).GetAwaiter().GetResult();
}
