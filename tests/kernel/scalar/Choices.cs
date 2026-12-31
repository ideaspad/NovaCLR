namespace Nova.Scalar;

public static class Choices
{
    // Same name and width, different metadata signatures. The i32 overload
    // deliberately follows the u32 overload.
    public static int Map(uint value) => -71;
    public static int Map(int value) => value - 3;
    public static int Map(int a, int b) => a * 10 + b;
    public static int Map() => 91;

    public static int Merge(int x) => 1000 + (x < 0 ? -x : x + 1);

    public static int Swap(int count)
    {
        int a = 3;
        int b = 7;
        while (count > 0)
        {
            int saved = a;
            a = b;
            b = saved;
            count--;
        }
        return 10 * a + b;
    }

    // Neither method is called by the reference runner.
    public static int Forever() { while (true) { } }
    public static int Unrelated(int value) => Absent.Double(value);
}
