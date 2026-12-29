public static class LocalBridge
{
    public static void Forward<T>(scoped ref T target, scoped in T next, out T old) where T : struct
    {
        BorrowExtensions.Relay(ref target, in next, out old);
    }
}

public static class LocalCases
{
    private delegate void Update(scoped ref uint item, in uint next, out uint previous);

    private static void Assign<T>(scoped ref T item, scoped in T next, out T previous) where T : struct
    {
        previous = item;
        item = next;
    }

    public static int Direct(int x)
    {
        uint a = unchecked((uint)(x - 7)), b = unchecked((uint)(x + 1));
        Assign(ref a, in b, out var before);
        return unchecked((int)(a >> 1) + 3 * (int)(before >> 2));
    }

    public static int Lambda(int x)
    {
        Update apply = (scoped ref item, in next, out previous) =>
        {
            previous = item;
            item = next;
        };
        uint a = unchecked((uint)(x + 129)), b = unchecked((uint)(x - 1));
        apply(ref a, in b, out var before);
        return unchecked((int)(a >> 2) + 5 * (int)(before >> 1));
    }

    public static int TwoClosures(int x)
    {
        long a = (long)x << 32, b = (long)(x + 3) << 32;
        ulong c = unchecked((ulong)(x - 13)) << 32, d = unchecked((ulong)(x + 41)) << 32;
        LocalBridge.Forward(ref a, in b, out var oldA);
        LocalBridge.Forward(ref c, in d, out var oldC);
        return unchecked((int)(a >> 32) + 3 * (int)(c >> 32) + 5 * (int)(oldA >> 32) + 7 * (int)(oldC >> 32));
    }
}
