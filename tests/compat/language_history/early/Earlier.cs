using System;

public class Earlier
{
    private static int Difference(int left, int right) { return left - right; }

    public static int V1(int x)
    {
        int[] values = new int[2];
        values[0] = x;
        values[1] = ~x;
        try { return values[x & 3]; }
        catch (IndexOutOfRangeException) { return x ^ 19; }
    }

#if V2
    private delegate int Operation(int left, int right);

    public static int V2(int x)
    {
        Operation op = Difference;
        return op(3, x);
    }
#endif
#if V3
    public static int V3(int x)
    {
        var data = new[] { x, ~x };
        return data[1] * 7 + data[0];
    }
#endif
#if V4
    public static int V4(int x) { return Difference(right: x, left: 41); }
#endif
#if V5
    private static string Caller([System.Runtime.CompilerServices.CallerMemberName] string name = "")
    {
        return name;
    }

    public static int V5(int x) { return x + Caller().Length; }
#endif
#if V6
    public static int V6(int x) => x + nameof(Difference).Length;
#endif
#if V7
    private static void Store(int value, out int result) { result = ~value; }

    public static int V7(int x)
    {
        Store(x, out int other);
        return other ^ 7;
    }
#endif
#if V71
    public static int V71(int x) { return Difference(default, x); }
#endif
#if V72
    public static int V72(int x) { return Difference(left: x, 59); }
#endif
}
