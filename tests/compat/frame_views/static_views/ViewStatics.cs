using System;
using System.Runtime.CompilerServices;

public static class ViewSlot<T>
{
    [ThreadStatic] public static int[] Cells;

    static ViewSlot()
    {
        GC.Collect();
        StaticProbe.Starts++;
    }
}

public static class StaticProbe
{
    public static int Starts;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Open<T>(int x)
    {
        RuntimeHelpers.RunClassConstructor(typeof(ViewSlot<T>).TypeHandle);
        return x & 31;
    }

    public static int Prime(int x)
    {
        // A floating element address is the sole owner during the first
        // initializer for each closure. All later threads reuse those types.
        int a = (int)((new float[1])[0] += Open<int>(x));
        int b = (int)((new float[1])[0] += Open<long>(~x));
        ViewSlot<int>.Cells = new int[] { unchecked(x + 23), a };
        ViewSlot<long>.Cells = new int[] { x ^ 191, b, ~x };
        return Read(x);
    }

    public static int Read(int x)
    {
        GC.Collect();
        int[] a = ViewSlot<int>.Cells;
        int[] b = ViewSlot<long>.Cells;
        if (a == null && b == null) return -61 - Starts;
        return unchecked(37 * a[0] + 41 * b[0] + 211 * a[1] + 223 * b[1] + 1009 * Starts);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Deferred(int x)
    {
        GC.Collect();
        return unchecked(ViewSlot<int>.Cells[0] + ViewSlot<long>.Cells[0] + x);
    }

    public static int Store(int x)
    {
        // The location and a partially initialized array both outlive Deferred.
        ((x & 1) != 0 ? ref ViewSlot<int>.Cells : ref ViewSlot<long>.Cells) =
            new int[] { Deferred(x), x ^ 47, 11, 19 };
        return Read(x);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Fault(int x, ref int cleanup)
    {
        var segment = new ArraySegment<int>(ViewSlot<int>.Cells);
        var cursor = segment.GetEnumerator();
        segment = default;
        try
        {
            return 37 / (x == 0 ? 1 : 0);
        }
        finally
        {
            GC.Collect();
            cleanup = cursor.MoveNext() ? cursor.Current : 0;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Replace(int x)
    {
        // First-pass search replaces the old static root. Fault's live cursor
        // must preserve the old array through this collection and its finally.
        ViewSlot<int>.Cells = new int[] { x ^ 17, x ^ 53, 23, 29 };
        GC.Collect();
        return (x & 1) != 0;
    }

    public static int Filter(int x)
    {
        int cleanup = 0, decision;
        try
        {
            ((x & 1) != 0 ? ref ViewSlot<int>.Cells : ref ViewSlot<long>.Cells) =
                new int[] { Fault(x | 1, ref cleanup), x };
            decision = 3;
        }
        catch (DivideByZeroException) when (Replace(x))
        {
            decision = 101;
        }
        catch (DivideByZeroException)
        {
            decision = 137;
        }
        return Read(x) ^ cleanup ^ decision;
    }

    public static int Clear(int x)
    {
        ViewSlot<int>.Cells = null;
        ViewSlot<long>.Cells = null;
        return Read(x);
    }

    // Only the native test reads the VM's logical payload for the image.
    public static int Live(int x) => (int)GC.GetTotalMemory(true);
}

public static class ViewStatics
{
    public static int SuspendedStore(int x)
    {
        StaticProbe.Prime(x);
        int answer = StaticProbe.Store(x);
        StaticProbe.Clear(x);
        return answer;
    }

    public static int SuspendedFilter(int x)
    {
        StaticProbe.Prime(x);
        int answer = StaticProbe.Filter(x);
        StaticProbe.Clear(x);
        return answer;
    }
}
