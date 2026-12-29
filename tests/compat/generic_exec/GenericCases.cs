public static class GenericCases
{
    private static T Identity<T>(T value) => value;
    private static T Constrained<T>(T value) where T : struct => value;

    private static T Select<T>(T first, T second, int key)
    {
        if (key < 0)
            return second;
        return first;
    }

    private static T Walk<T>(T left, T right, int steps) where T : struct
    {
        T current = left;
        for (int i = 0; i < steps; ++i)
            current = (i & 1) == 0 ? right : left;
        return current;
    }

    private static U Pair<T, U>(T tag, U first, U second, int key) where U : struct
    {
        U result = first;
        if ((key & 1) != 0)
            result = second;
        return result;
    }

    private static V Triple<T, U, V>(T key, U item, V left, V right, int steps)
        where T : struct where U : struct where V : struct
    {
        V current = left;
        for (int i = 0; i < steps; ++i)
            current = i == 1 ? left : right;
        return current;
    }

    public static int Plain(int x) => Identity<int>(x);
    public static int Restricted(int x) => Constrained<int>(~x);
    public static int Branch(int x) => Select<int>(x + 7, x - 11, x);
    public static int Local(int x) => Walk<int>(x, ~x, x & 3);
    public static int Repeat(int x) => Select<int>(x, x + 1, x) - Select<int>(x + 2, x - 1, ~x);
    public static int Second(int x) => Pair<int, int>(x, x + 5, x - 7, x);
    public static int Third(int x) => Triple<int, int, int>(1, 2, x, -x, x & 3);
}
