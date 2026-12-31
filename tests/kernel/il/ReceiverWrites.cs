using System;
using System.Runtime.CompilerServices;

[module: SkipLocalsInit]

namespace Distribution;

public static class Receivers
{
    private struct Ticket
    {
        internal uint Code;

        internal Ticket(uint code)
        {
#if REWRITE
            Code = code - 1;
            Code += 1;
#else
            Code = code;
#endif
        }
    }

    private struct Limit
    {
        internal int Low, High;

        internal Limit(int value)
        {
            if (value < 0)
            {
                High = value + 3;
                Low = value - 3;
                return;
            }
            Low = value - 7;
            High = value + 8;
        }

        internal Limit(int left, int right) : this(left + right) { }
    }

    private sealed class Tag { internal int Label; }

    private struct Parcel
    {
        internal Tag First, Second;
        internal Parcel(int value)
        {
            First = new Tag { Label = value };
            GC.Collect();
            Second = new Tag { Label = First.Label + 5 };
        }
    }

    private struct Record
    {
        internal int Offset;
        internal Record(int n, ref int log)
        {
            log += 7;
            if (n < 0)
                throw null;
            Offset = n * 3;
            log += 9;
        }
    }

    private static int Get(ref Ticket item) => (int)item.Code;
    private static int Width(ref Limit item) => item.High - item.Low;
    private static int Process(ref Parcel item) => item.First.Label - 3 * item.Second.Label;
    private static int Read(ref Record item) => item.Offset;

    public static int Direct(int n)
    {
        Ticket value = new Ticket((uint)n);
        return Get(ref value);
    }

    public static int Branch(int n)
    {
        Limit value = new Limit(n);
        return Width(ref value);
    }

    public static int Chain(int n)
    {
        Limit value = new Limit(n, 2);
        return Width(ref value);
    }

    public static int References(int n)
    {
        Parcel value = new Parcel(n);
        GC.Collect();
        return Process(ref value);
    }

    public static int Throw(int n)
    {
        int log = 5;
        try
        {
            Record data = new Record(n, ref log);
            return Read(ref data) + log;
        }
        catch (NullReferenceException)
        {
            return log;
        }
    }

    public static int Preinitialized(int n)
    {
        Ticket value = default;
        value = new Ticket((uint)n);
        return Get(ref value);
    }
}
