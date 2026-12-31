using System;
using System.Runtime.CompilerServices;

[module: SkipLocalsInit]

namespace Distribution;

public interface IChannel
{
    bool TrySend(out int first, int payload, out int second);
}

public sealed class LocalChannel : IChannel
{
    public bool TrySend(out int first, int payload, out int second)
    {
        first = payload + 1;
        second = payload - 2;
        return payload > 0;
    }
}

public sealed class RemoteChannel : IChannel
{
    public bool TrySend(out int first, int payload, out int second)
    {
        if (payload == -7) throw null;
#if REWRITE
        if (payload >= 0)
        {
            first = payload * 5;
            second = payload * 8;
            return false;
        }
        second = payload + 21;
        first = payload - 11;
        return true;
#else
        if (payload < 0)
        {
            second = payload + 21;
            first = payload - 11;
            return true;
        }
        first = payload * 5;
        second = payload * 8;
        return false;
#endif
    }
}

public static class Sender
{
    private static IChannel Select(int n)
    {
#if REWRITE
        if ((n & 1) == 0) return new LocalChannel();
        return new RemoteChannel();
#else
        if ((n & 1) != 0) return new RemoteChannel();
        return new LocalChannel();
#endif
    }

    private static int Touch(int n, ref int counter)
    {
        counter += 5;
        return n;
    }

    public static int Ordered(int n)
    {
        Select(n).TrySend(out int x, n + 23, out int y);
        return x * 11 + y;
    }

    public static int Shared(int n)
    {
        Select(n).TrySend(out int x, n + 23, out x);
        return x;
    }

    public static int Status(int n)
    {
        bool sent = Select(n).TrySend(out int x, n + 23, out int y);
        return sent ? x - y : x + y;
    }

    public static int Swapped(int n)
    {
        Select(n).TrySend(out int y, n + 23, out int x);
        return x * 11 + y;
    }

    public static int Fault(int n)
    {
        int counter = 4;
        try
        {
            Select(n | 1).TrySend(out int x, Touch(n < 0 ? -7 : n, ref counter), out int y);
            return counter + x - y;
        }
        catch (NullReferenceException)
        {
            return 100 + counter;
        }
    }

    public static int NullableReceiver(int n)
    {
        IChannel target = n < 0 ? null : Select(n);
        int counter = 4;
        try
        {
            target.TrySend(out int x, Touch(n, ref counter), out int y);
            return counter + x - y;
        }
        catch (NullReferenceException)
        {
            return 100 + counter;
        }
    }
}
