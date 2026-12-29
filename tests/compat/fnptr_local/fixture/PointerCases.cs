public static unsafe class PointerCases
{
    private static int Left(int x) => unchecked(x * 5 + 17);
    private static int Right(int x) => unchecked(11 - x * 3);
    private static int Quotient(int x) => 731 / x;

    public static int Select(int x)
    {
        delegate* managed<int, int> target;
        if (x < 0)
            target = &Left;
        else
            target = &Right;
        return target(x);
    }

    public static int Reuse(int x)
    {
        delegate* managed<int, int> target = &Left;
        int first = target(x);
        if ((x & 1) != 0)
            target = &Right;
        return unchecked(target(first) + target(x));
    }

    public static int Copy(int x)
    {
        delegate* managed<int, int> first = &Left;
        delegate* managed<int, int> second = &Right;
        if (x < 0)
        {
            delegate* managed<int, int> saved = first;
            first = second;
            second = saved;
        }
        return first(second(x));
    }

    public static int Divide(int x)
    {
        delegate* managed<int, int> target;
        if (x < 0)
            target = &Right;
        else
            target = &Quotient;
        return target(x);
    }
}
