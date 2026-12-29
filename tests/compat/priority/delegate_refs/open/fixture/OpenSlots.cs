using System;

public static class OpenSlots
{
    private sealed class Target
    {
        public int Total;
        public int Add(int x) => Total = unchecked(Total + x);
        public int Wrong(string x) => x.Length;
    }

    // The test writer redirects only the ldftn operand of this binding.
    private static int Proxy(Target target, int x) => unchecked(x + 11);

    public static int Exercise(int x)
    {
        var callback = new Func<Target, int, int>(Proxy);
        var first = new Target { Total = 7 };
        var second = new Target { Total = 19 };
        var pair = callback + callback;
        int result = callback(first, x);
        result ^= pair(second, x);
        if (callback.Target == null) result ^= 32;
        try { result ^= callback(null, x); }
        catch (NullReferenceException) { result ^= 64; }
        return unchecked(result + first.Total + 13 * second.Total);
    }
}
