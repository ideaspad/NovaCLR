using System;
using System.Runtime.CompilerServices;

namespace Shipping;

public static class Inventory
{
    private sealed class Item { internal int Number; }

    private struct Shipment
    {
        internal Item First;
        internal Item Last;
    }

    private static void Write(out Shipment value, int step, ref int observed)
    {
        if (step < 0)
            throw null;
        value.First = new Item { Number = 3 };
        GC.Collect();
        observed = value.First.Number;
        if (step == 0)
            throw null;
#if REWRITE
        if (step == 1)
        {
            value.Last = new Item { Number = 6 };
            return;
        }
        value.Last = new Item { Number = 7 };
#else
        value.Last = new Item { Number = step == 1 ? 6 : 7 };
#endif
    }

    // The first new object must remain alive across the collection in Write.
    [SkipLocalsInit]
    public static int Fresh(int step)
    {
        int observed = 0;
        try
        {
            Write(out Shipment current, step, ref observed);
            GC.Collect();
            return observed * 100 + current.First.Number * 10 + current.Last.Number;
        }
        catch (NullReferenceException) when (step <= 0)
        {
            return 1000 + observed;
        }
    }

    public static int Previous(int step)
    {
        int observed = 0, filtered = 0;
        Shipment current = new Shipment
        {
            First = new Item { Number = 8 },
            Last = new Item { Number = 9 }
        };
        try
        {
            Write(out current, step, ref observed);
            return observed * 100 + current.First.Number * 10 + current.Last.Number;
        }
        catch (NullReferenceException) when ((filtered = current.First.Number) > 0)
        {
            GC.Collect();
            return filtered * 1000 + observed * 100 + current.First.Number * 10 + current.Last.Number;
        }
    }

    private struct Counts
    {
        internal int In;
        internal int Out;
    }

    private static int Adjust(ref int count, int sign)
    {
        if (sign < 0)
            return 4;
        count = 7;
        return 4;
    }

    private static int Assign(out int debit, int sign, out int credit)
    {
        debit = sign + 6;
        credit = sign + 3;
        return 4;
    }

    public static int Conditional(int sign)
    {
        Counts totals = new Counts { In = 3, Out = 9 };
        int status = Adjust(ref totals.In, sign);
        return status * 100 + totals.In * 10 + totals.Out;
    }

    public static int Distinct(int sign)
    {
        Counts totals = new Counts { In = 3, Out = 9 };
        int status = Assign(out totals.In, sign, out totals.Out);
        return status * 100 + totals.In * 10 + totals.Out;
    }

    public static int Shared(int sign)
    {
        Counts totals = new Counts { In = 3, Out = 9 };
        int status = Assign(out totals.In, sign, out totals.In);
        return status * 100 + totals.In * 10 + totals.Out;
    }

    private static void Stop(out int count, int sign)
    {
        if (sign >= 0)
            count = 7;
        throw null;
    }

    public static int AlwaysThrows(int sign)
    {
        int count = 3;
        try { Stop(out count, sign); }
        catch (NullReferenceException) { return 500 + count; }
        return -1;
    }
}
