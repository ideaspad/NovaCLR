namespace Calls;

public static class Scalars
{
    public static T Choose<T>(int selector, T first, T second) => selector < 0 ? first : second;
    private static T Hidden<T>(T value) => value;
    public static int Quotient<T>(int a, int b) where T : struct => a / b;
    public static int Scale<T>(int a) => checked(3 * a - 7);
    public static int Transform<T>(int a) => unchecked((a << 3) ^ (a >>> 2));
    public static int Transform<T, U>(int a) => unchecked((a * 9) + 23);
    public static int Constant<T>() => -37;
    public static U Last<T, U>(int count, U first, U second)
    {
        U result = second;
        for (int i = 0; i < (count & 7); ++i)
            result = (i & 2) == 0 ? first : second;
        return result;
    }
    public static int Tally<T>(int input)
    {
        int total = 0;
        for (int i = 0; i < (input & 15); ++i)
            total += (i + input) ^ (i << 2);
        return total;
    }
    public static int Select<T>(int input) => input switch
    {
        0 => 17, 1 => 4, 2 => 32, 3 => -2, 4 => -70, 5 => 81, _ => 19
    };
}

public sealed class Cell<T> where T : struct
{
    public static T Mirror(T value) => value;
    public static U Project<U>(T first, U second) => second;
    public static T Pick<U>(int count, T first, T second)
    {
        T result = first;
        for (int i = 0; i < (count & 7); ++i)
            result = (i & 1) == 0 ? second : first;
        return result;
    }
}

// Only supplies metadata references. The oracle and native runner invoke
// the resolved methods directly and never execute these two methods.
public static class Sites<T> where T : struct
{
    public static U Forward<U>(T x, U y) => Cell<T>.Project(x, y);
    public static int Materialize(int x) =>
        Scalars.Choose(x, x + 1, x - 1) + Scalars.Quotient<int>(x, 3) +
        Scalars.Scale<int>(x) + Cell<int>.Project(x, x + 2) +
        Scalars.Last<int, int>(x, x, ~x) + Cell<int>.Pick<int>(x, x, ~x);
}

public sealed class Unsupported
{
    public static int Field;
    public int Instance<T>(int value) => value;
    public static int Call<T>(int value) => Helper(value);
    private static int Helper(int value) => value + 1;
    public static int Read<T>(int value) => Field + value;
    public static int Handler<T>(int value)
    {
        try { return 1 / value; }
        catch (System.DivideByZeroException) { return 0; }
    }
    public static int Reference<T>(string text) => text.Length;
    public static int Constraint<T>(int value) where T : class => value;
    public static int ByRef<T>(ref int value) => value;
    public static long Wide<T>(int value) => value;
    public static int WideLocal<T>(int value)
    {
        long total = 0;
        for (int i = 0; i < (value & 7); ++i) total += value;
        return (int)total;
    }
}

public static class Initialized
{
    static Initialized() => throw new System.InvalidOperationException();
    public static int Run<T>(int value) => value;
}
