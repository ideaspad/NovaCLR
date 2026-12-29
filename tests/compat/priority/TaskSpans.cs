using System;
using System.Threading.Tasks;

public static class TaskSpanCases
{
    public static int Pair(int x)
    {
        var left = Task.FromResult(x);
        var right = Task.FromResult(~x);
        int[] result = Task.WhenAll(left, right).GetAwaiter().GetResult();
        return unchecked(result.Length + 7 * result[0] + 11 * result[1]);
    }

    public static int Shared(int x)
    {
        var first = Task.FromResult(x);
        var second = Task.FromResult(x ^ 17);
        int[] result = Task.WhenAll(first, second, first).GetAwaiter().GetResult();
        return unchecked(result[0] * 31 + result[1] * 7 + result[2]);
    }

    public static int Four(int x)
    {
        var first = Task.FromResult(x);
        var second = Task.FromResult(~x);
        int[] result = Task.WhenAll(first, first, second, Task.FromResult(13)).GetAwaiter().GetResult();
        return unchecked(3 * result[0] - 17 * result[1] + result[2] + 5 * result[3]);
    }

    public static int RejectNull(int x)
    {
        var first = Task.FromResult(x);
        try { _ = Task.WhenAll<int>(first, null, first); }
        catch (ArgumentException) { return x ^ 73; }
        return -1;
    }
}
