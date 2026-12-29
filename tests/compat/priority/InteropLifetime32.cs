using System;
using System.Runtime.InteropServices.ComTypes;

public static class InteropLifetime32Cases
{
    private static object saved;
    private static object pending;

    private static CONNECTDATA Make(int seed)
    {
        CONNECTDATA value = default;
        value.pUnk = seed;
        for (int i = 0; i < 8192; ++i) value.dwCookie = seed + i;
        return value;
    }

    public static int BoxAcrossCalls(int x)
    {
        object previous = saved;
        var value = Make(x);
        saved = value;
        value.dwCookie = ~x;
        object modified = value;
        GC.Collect();
        var before = previous == null ? default : (CONNECTDATA)previous;
        var current = (CONNECTDATA)saved;
        int prior = previous == null ? x : before.dwCookie + (int)before.pUnk;
        return prior ^ current.dwCookie ^ (int)current.pUnk ^ ((CONNECTDATA)modified).dwCookie;
    }

    private static void PublishAndThrow(int x)
    {
        pending = Make(x);
        throw new InvalidOperationException();
    }

    public static int BoxAfterThrow(int x)
    {
        object previous = pending;
        try { PublishAndThrow(x); }
        catch (InvalidOperationException)
        {
            GC.Collect();
            var value = (CONNECTDATA)pending;
            int prior = previous == null ? ~x : ((CONNECTDATA)previous).dwCookie;
            return prior ^ value.dwCookie ^ (int)value.pUnk;
        }
        return 0;
    }
}
