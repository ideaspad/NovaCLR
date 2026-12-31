using System;
using System.Runtime.CompilerServices;

[module: SkipLocalsInit]

namespace Distribution;

public static class Parcels
{
    private sealed class Tag { public int Number; }

    private struct Pair
    {
        internal Tag Origin;
        internal Tag Destination;
    }

    private struct Box
    {
        internal Pair Route;
        internal int Zone;
    }

    private static int Read(Pair value) => value.Origin.Number * 3 + value.Destination.Number;

    public static int Complete(int n)
    {
        Pair value;
#if REWRITE
        value.Destination = new Tag { Number = n - 6 };
        GC.Collect();
        value.Origin = new Tag { Number = n + 4 };
#else
        value.Origin = new Tag { Number = n + 4 };
        GC.Collect();
        value.Destination = new Tag { Number = n - 6 };
#endif
        GC.Collect();
        return Read(value);
    }

    public static int Partial(int n)
    {
        Pair value;
        value.Origin = new Tag { Number = n };
        GC.Collect();
        int x = value.Origin.Number;
        value.Destination = new Tag { Number = x + 2 };
        return Read(value);
    }

    public static int Joint(int n)
    {
        Pair data;
        if (n < 0)
            data.Origin = new Tag { Number = n - 9 };
        else
            data.Origin = new Tag { Number = n + 10 };
        GC.Collect();
        data.Destination = new Tag { Number = n };
        return Read(data);
    }

    public static int Nested(int n)
    {
        Box box;
        box.Route.Origin = new Tag { Number = n };
        GC.Collect();
        box.Route.Destination = new Tag { Number = n + 1 };
        box.Zone = 8;
        return box.Route.Origin.Number + box.Route.Destination.Number + box.Zone;
    }

    public static int Catch(int n)
    {
        Pair data;
        data.Origin = new Tag { Number = n + 3 };
        try
        {
            if (n < 0)
                throw null;
            data.Destination = new Tag { Number = n };
            return Read(data);
        }
        catch (NullReferenceException)
        {
            GC.Collect();
            return data.Origin.Number;
        }
    }

    public static int Different(int n)
    {
        Pair first, second;
        first.Origin = new Tag { Number = n };
        second.Destination = new Tag { Number = n + 2 };
        GC.Collect();
        first.Destination = new Tag { Number = second.Destination.Number + 4 };
        second.Origin = first.Origin;
        return Read(first) - Read(second);
    }
}
