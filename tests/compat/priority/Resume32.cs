using System;
using System.Threading.Tasks;

internal static class ResumeExtensions32
{
    extension(int value)
    {
        public int Shifted => value * 5 + 11;
        public int Masked => value ^ 0x295;
    }
}

public static class Resume32Cases
{
    private static async Task<int> Mixed(int x)
    {
        int before = await Task.FromResult(x);
        await Task.Yield();
        return before.Shifted;
    }

    private static async Task<int> Single(int x)
    {
        await Task.Yield();
        return x.Masked;
    }

    private static async Task<int> Multiple(int x)
    {
        await Task.Yield();
        int a = await Task.FromResult(x.Shifted);
        await Task.Yield();
        return a.Masked;
    }

    private static async Task<int> Nested(int x)
    {
        int result = await Single(x);
        await Task.Yield();
        return result.Shifted;
    }

    private static async Task<int> Fault(int x)
    {
        await Task.Yield();
        if (x < 0) throw new ArgumentException();
        return x.Shifted;
    }

    private static async Task<int> Collect(int x)
    {
        int saved = x.Shifted;
        await Task.Yield();
        GC.Collect();
        return saved ^ x.Masked;
    }

    public static int ResumeExtension(int x) => Mixed(x).GetAwaiter().GetResult();
    public static int Repeated(int x) => Multiple(x).Result;
    public static int Compose(int x) => Nested(x).GetAwaiter().GetResult();
    public static int Capture(int x) => Collect(x).GetAwaiter().GetResult();

    public static int Exceptions(int x)
    {
        var task = Fault(x);
        try { return task.GetAwaiter().GetResult(); }
        catch (ArgumentException) { return task.IsFaulted ? 1 : 2; }
    }

    public static int TwoPending(int x)
    {
        var a = Mixed(x);
        var b = Single(x + 2);
        GC.Collect();
        return b.Result + a.Result;
    }

    public static int Probe(int x)
    {
        var awaiter = Task.Yield().GetAwaiter();
        if (awaiter.IsCompleted) return -3;
        awaiter.GetResult();
        return x + 2;
    }
}
