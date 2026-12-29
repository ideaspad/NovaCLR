#pragma warning disable SYSLIB0054 // Deliberate .NET 10 coverage of the legacy Thread volatile overloads.
using System.Threading;

public static class Thread23Cases
{
    public static int Barrier(int x)
    {
        Thread.MemoryBarrier();
        Volatile.ReadBarrier();
        int value = Volatile.Read(ref x);
        Volatile.WriteBarrier();
        Interlocked.MemoryBarrier();
        return value;
    }

    public static int Alias(int x)
    {
        int[] a = new int[2];
        ref int alias = ref a[1];
        Volatile.Write(ref alias, x);
        int old = Interlocked.Exchange(ref a[1], x ^ 71);
        int seen = Interlocked.CompareExchange(ref alias, x - 1, x ^ 71);
        return old + 3 * seen + 7 * Volatile.Read(ref a[1]) + a[0];
    }

    public static int Boolean(int x)
    {
        bool flag = x == 0;
        bool read = Volatile.Read(ref flag);
        Volatile.Write(ref flag, x > 0);
        return (read ? 1 : 2) + (flag ? 4 : 8);
    }

    public static int Signed(int x)
    {
        int initial = (int)x;
        int location = (int)7;
        int old = Interlocked.Exchange(ref location, initial);
        int good = Interlocked.CompareExchange(ref location, (int)17, initial);
        int miss = Interlocked.CompareExchange(ref location, initial, (int)19);
        int after = location;
        Volatile.Write(ref location, initial);
        int read = Volatile.Read(ref location);
        Thread.VolatileWrite(ref location, read);
        int seen = Thread.VolatileRead(ref location);
        int increment = Interlocked.Increment(ref location);
        int decrement = Interlocked.Decrement(ref location);
        int added = Interlocked.Add(ref location, initial);
        int prior = Interlocked.And(ref location, (int)0x7fff);
        int masked = Interlocked.Or(ref location, (int)0x80);
        return (int)old + (int)good * 3 + (int)miss * 5 + (int)after * 7
            + (int)read * 11 + (int)seen * 13 + (int)location * 17
            + (int)increment * 19 + (int)decrement * 23 + (int)added * 29
            + (int)prior * 31 + (int)masked * 37;
    }

    public static int Unsigned(int x)
    {
        uint initial = (uint)x;
        uint location = (uint)7;
        uint old = Interlocked.Exchange(ref location, initial);
        uint good = Interlocked.CompareExchange(ref location, (uint)17, initial);
        uint miss = Interlocked.CompareExchange(ref location, initial, (uint)19);
        uint after = location;
        Volatile.Write(ref location, initial);
        uint read = Volatile.Read(ref location);
        Thread.VolatileWrite(ref location, read);
        uint seen = Thread.VolatileRead(ref location);
        uint increment = Interlocked.Increment(ref location);
        uint decrement = Interlocked.Decrement(ref location);
        uint added = Interlocked.Add(ref location, initial);
        uint prior = Interlocked.And(ref location, (uint)0x7fff);
        uint masked = Interlocked.Or(ref location, (uint)0x80);
        return (int)old + (int)good * 3 + (int)miss * 5 + (int)after * 7
            + (int)read * 11 + (int)seen * 13 + (int)location * 17
            + (int)increment * 19 + (int)decrement * 23 + (int)added * 29
            + (int)prior * 31 + (int)masked * 37;
    }

    public static int Long(int x)
    {
        long initial = ((long)x << 32) | (uint)(x ^ 91);
        long location = (long)7;
        long old = Interlocked.Exchange(ref location, initial);
        long good = Interlocked.CompareExchange(ref location, (long)17, initial);
        long miss = Interlocked.CompareExchange(ref location, initial, (long)19);
        long after = location;
        Volatile.Write(ref location, initial);
        long read = Volatile.Read(ref location);
        Thread.VolatileWrite(ref location, read);
        long seen = Thread.VolatileRead(ref location);
        long increment = Interlocked.Increment(ref location);
        long decrement = Interlocked.Decrement(ref location);
        long added = Interlocked.Add(ref location, initial);
        long prior = Interlocked.And(ref location, (long)0x7fff);
        long masked = Interlocked.Or(ref location, (long)0x80);
        long now = Interlocked.Read(ref location);
        return (int)old + (int)(good ^ (good >> 32)) * 3 + (int)miss * 5 + (int)after * 7
            + (int)(read ^ (read >> 32)) * 11 + (int)(seen ^ (seen >> 32)) * 13 + (int)(location ^ (location >> 32)) * 17
            + (int)(increment ^ (increment >> 32)) * 19 + (int)(decrement ^ (decrement >> 32)) * 23 + (int)(added ^ (added >> 32)) * 29
            + (int)(prior ^ (prior >> 32)) * 31 + (int)(masked ^ (masked >> 32)) * 37 + (int)(now ^ (now >> 32)) * 41;
    }

    public static int ULong(int x)
    {
        ulong initial = ((ulong)x << 32) | (uint)(x ^ 91);
        ulong location = (ulong)7;
        ulong old = Interlocked.Exchange(ref location, initial);
        ulong good = Interlocked.CompareExchange(ref location, (ulong)17, initial);
        ulong miss = Interlocked.CompareExchange(ref location, initial, (ulong)19);
        ulong after = location;
        Volatile.Write(ref location, initial);
        ulong read = Volatile.Read(ref location);
        Thread.VolatileWrite(ref location, read);
        ulong seen = Thread.VolatileRead(ref location);
        ulong increment = Interlocked.Increment(ref location);
        ulong decrement = Interlocked.Decrement(ref location);
        ulong added = Interlocked.Add(ref location, initial);
        ulong prior = Interlocked.And(ref location, (ulong)0x7fff);
        ulong masked = Interlocked.Or(ref location, (ulong)0x80);
        ulong now = Interlocked.Read(ref location);
        return (int)old + (int)(good ^ (good >> 32)) * 3 + (int)miss * 5 + (int)after * 7
            + (int)(read ^ (read >> 32)) * 11 + (int)(seen ^ (seen >> 32)) * 13 + (int)(location ^ (location >> 32)) * 17
            + (int)(increment ^ (increment >> 32)) * 19 + (int)(decrement ^ (decrement >> 32)) * 23 + (int)(added ^ (added >> 32)) * 29
            + (int)(prior ^ (prior >> 32)) * 31 + (int)(masked ^ (masked >> 32)) * 37 + (int)(now ^ (now >> 32)) * 41;
    }

    public static int Short(int x)
    {
        short initial = (short)x;
        short location = (short)7;
        short old = Interlocked.Exchange(ref location, initial);
        short good = Interlocked.CompareExchange(ref location, (short)17, initial);
        short miss = Interlocked.CompareExchange(ref location, initial, (short)19);
        short after = location;
        Volatile.Write(ref location, initial);
        short read = Volatile.Read(ref location);
        Thread.VolatileWrite(ref location, read);
        short seen = Thread.VolatileRead(ref location);
        return (int)old + (int)good * 3 + (int)miss * 5 + (int)after * 7
            + (int)read * 11 + (int)seen * 13 + (int)location * 17;
    }

    public static int UShort(int x)
    {
        ushort initial = (ushort)x;
        ushort location = (ushort)7;
        ushort old = Interlocked.Exchange(ref location, initial);
        ushort good = Interlocked.CompareExchange(ref location, (ushort)17, initial);
        ushort miss = Interlocked.CompareExchange(ref location, initial, (ushort)19);
        ushort after = location;
        Volatile.Write(ref location, initial);
        ushort read = Volatile.Read(ref location);
        Thread.VolatileWrite(ref location, read);
        ushort seen = Thread.VolatileRead(ref location);
        return (int)old + (int)good * 3 + (int)miss * 5 + (int)after * 7
            + (int)read * 11 + (int)seen * 13 + (int)location * 17;
    }

    public static int Float(int x)
    {
        float initial = (float)(x & 4095);
        float location = (float)7;
        float old = Interlocked.Exchange(ref location, initial);
        float good = Interlocked.CompareExchange(ref location, (float)17, initial);
        float miss = Interlocked.CompareExchange(ref location, initial, (float)19);
        float after = location;
        Volatile.Write(ref location, initial);
        float read = Volatile.Read(ref location);
        Thread.VolatileWrite(ref location, read);
        float seen = Thread.VolatileRead(ref location);
        return (int)old + (int)good * 3 + (int)miss * 5 + (int)after * 7
            + (int)read * 11 + (int)seen * 13 + (int)location * 17;
    }

    public static int Double(int x)
    {
        double initial = (double)x;
        double location = (double)7;
        double old = Interlocked.Exchange(ref location, initial);
        double good = Interlocked.CompareExchange(ref location, (double)17, initial);
        double miss = Interlocked.CompareExchange(ref location, initial, (double)19);
        double after = location;
        Volatile.Write(ref location, initial);
        double read = Volatile.Read(ref location);
        Thread.VolatileWrite(ref location, read);
        double seen = Thread.VolatileRead(ref location);
        return (int)old + (int)good * 3 + (int)miss * 5 + (int)after * 7
            + (int)read * 11 + (int)seen * 13 + (int)location * 17;
    }

    public static int Native(int x)
    {
        nint initial = (nint)x;
        nint location = (nint)7;
        nint old = Interlocked.Exchange(ref location, initial);
        nint good = Interlocked.CompareExchange(ref location, (nint)17, initial);
        nint miss = Interlocked.CompareExchange(ref location, initial, (nint)19);
        nint after = location;
        Volatile.Write(ref location, initial);
        nint read = Volatile.Read(ref location);
        Thread.VolatileWrite(ref location, read);
        nint seen = Thread.VolatileRead(ref location);
        return (int)old + (int)good * 3 + (int)miss * 5 + (int)after * 7
            + (int)read * 11 + (int)seen * 13 + (int)location * 17;
    }

    public static int UNative(int x)
    {
        nuint initial = (nuint)x;
        nuint location = (nuint)7;
        nuint old = Interlocked.Exchange(ref location, initial);
        nuint good = Interlocked.CompareExchange(ref location, (nuint)17, initial);
        nuint miss = Interlocked.CompareExchange(ref location, initial, (nuint)19);
        nuint after = location;
        Volatile.Write(ref location, initial);
        nuint read = Volatile.Read(ref location);
        Thread.VolatileWrite(ref location, read);
        nuint seen = Thread.VolatileRead(ref location);
        return (int)old + (int)good * 3 + (int)miss * 5 + (int)after * 7
            + (int)read * 11 + (int)seen * 13 + (int)location * 17;
    }

    public static int FloatBits(int x)
    {
        float f = -0.0f;
        Interlocked.CompareExchange(ref f, 1.0f, 0.0f);
        int zero = System.BitConverter.SingleToInt32Bits(f);
        double d = System.BitConverter.Int64BitsToDouble(0x7ff8000000000001L);
        Interlocked.CompareExchange(ref d, 0.0, System.BitConverter.Int64BitsToDouble(0x7ff8000000000002L));
        long nan = System.BitConverter.DoubleToInt64Bits(d);
        Interlocked.CompareExchange(ref d, 7.0, System.BitConverter.Int64BitsToDouble(0x7ff8000000000001L));
        return zero ^ (int)nan ^ (int)d ^ x;
    }
}
#pragma warning restore SYSLIB0054
