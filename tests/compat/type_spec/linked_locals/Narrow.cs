public static class Narrow<T>
{
    // The loop keeps a generic local live across the back edge and writes
    // the old value into an argument. Storage widths can differ from I4.
    public static T Owner<U>(T left, T right, U other, int mask)
    {
        T value = left;
        for (int i = mask & 3; i > 0; --i)
        {
            T previous = value;
            value = right;
            right = previous;
        }
        return value;
    }

    public static U Method<U>(U left, U right, T other, int mask)
    {
        U value = right;
        int count = mask & 3;
        while (count > 0)
        {
            U previous = value;
            value = left;
            left = previous;
            --count;
        }
        return value;
    }
}
