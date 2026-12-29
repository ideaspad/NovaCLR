using System;
using System.Collections;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using System.Threading;

public static class SingleRoots
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Collect(int x)
    {
        GC.Collect(0);
        GC.Collect();
        return x & 1;
    }

    public static int ArrayLocal(int x)
    {
        var data = new float[3];
        data[2] = x & 127;
        GC.Collect();
        return (int)data[2] ^ x;
    }

    public static int WritableSlice(int x)
    {
        Span<float> view = new float[4];
        view = view.Slice(1, 2);
        view[1] = x & 127;
        GC.Collect(0);
        GC.Collect();
        return (int)(view[1] += 19);
    }

    public static int ReadonlySlice(int x)
    {
        ReadOnlySpan<float> view = new float[] { 11, x & 63, 71 };
        view = view.Slice(1, 2);
        GC.Collect();
        return (int)view[0] ^ x;
    }

    public static int ArrayOperand(int x) =>
        (int)(new float[] { x & 31, 73 })[Collect(x)];

    public static int AddressOperand(int x) =>
        (int)((new float[1])[0] += Collect(x) + 11);

    public static int DelegateOperand(int x) =>
        (int)(new float[] { x & 31, 79 })[new Func<int, int>(Collect)(x)];

    public static int ReadOnlyOperand(int x) =>
        Array.AsReadOnly(new int[] { x, ~x })[Collect(x)];

    public static int MatrixOperand(int x) =>
        (new int[2, 1])[Collect(x), 0] += x;

    public struct Holder
    {
        public int[] Cells;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int GenericFrame<T>(int x)
    {
        Holder held;
        held.Cells = new int[] { x & 15 };
        Span<float> pending = new float[2];
        pending[1] = x & 127;
        pending[0] = new Func<int, int>(Collect)(x);
        return (int)pending[1] * 3 + (int)pending[0] + held.Cells[0];
    }

    public static int TwoClosures(int x) =>
        GenericFrame<int>(x) ^ (GenericFrame<long>(~x) << 8);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int PrimeEmpty() => Array.Empty<float>().Length;

    public static int CachedEmpty(int x)
    {
        int length = PrimeEmpty();
        GC.Collect();
        return x ^ (length + Array.Empty<float>().Length);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Filter(int x)
    {
        GC.Collect();
        return (x & 1) == 0;
    }

    public static int ForeignUnwind(int x)
    {
        ReadOnlySpan<float> held = new float[] { x & 63, 71 };
        int marker = x, choice;
        try
        {
            choice = Borrow.Leaf.Raise(ref marker, x | 1);
        }
        catch (DivideByZeroException) when (Filter(x))
        {
            choice = 43;
        }
        catch (DivideByZeroException)
        {
            choice = 131;
        }
        finally
        {
            GC.Collect();
        }
        return (int)held[0] ^ marker ^ choice;
    }

    private static int ThreadFactory()
    {
        GC.Collect();
        return 1;
    }

    public static int ThreadOperand(int x)
    {
        var slot = new ThreadLocal<int>(new Func<int>(ThreadFactory));
        int result = (int)(new float[] { 9, x & 127 })[slot.Value];
        slot.Dispose();
        return result;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<int[]> MakeView(int x, int kind)
    {
        int[] source = kind == 3 ? new int[0] : new int[] { x, 233 };
        if (kind == 0) GC.KeepAlive(new ArraySegment<int>(source).Count);
        else if (kind == 1 || kind == 3) GC.KeepAlive(Array.AsReadOnly(source).Count);
        else GC.KeepAlive(source.GetEnumerator().MoveNext());
        return new WeakReference<int[]>(source);
    }

    private static int Released(int x, int kind)
    {
        var weak = MakeView(x, kind);
        GC.Collect();
        return weak.TryGetTarget(out _) ? -1 : kind + 11;
    }

    public static int SegmentReleased(int x) => Released(x, 0);
    public static int ReadOnlyReleased(int x) => Released(x, 1);
    public static int IteratorReleased(int x) => Released(x, 2);
    public static int EmptyReadOnlyReleased(int x) => Released(x, 3);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Walk(int depth, int x)
    {
        var view = Array.AsReadOnly(new int[] { x & 63, 101 });
        var segment = new ArraySegment<int>(new int[] { x & 127 });
        Span<float> values = new float[1];
        values[0] = x & 31;
        int next = depth == 0 ? Collect(x) : Walk(depth - 1, x >> 1);
        return next + view[0] + segment[0] + (int)values[0];
    }

    public static int RecursiveViews(int x) => Walk(5, x);

    public static int StructIterator(int x)
    {
        var cells = new Holder[1];
        cells[0].Cells = new int[] { x };
        var iterator = cells.GetEnumerator();
        cells = null;
        GC.Collect();
        return iterator.MoveNext() ? ((Holder)iterator.Current).Cells[0] : 107;
    }

    public static int SegmentAlive(int x)
    {
        var segment = new ArraySegment<int>(new int[] { 13, x });
        GC.Collect();
        return segment[1];
    }

    public static int CursorAlive(int x)
    {
        var segment = new ArraySegment<int>(new int[] { x, 77 });
        var cursor = segment.GetEnumerator();
        segment = default;
        GC.Collect();
        return cursor.MoveNext() ? cursor.Current : 97;
    }

    public static int ReadOnlyAlive(int x)
    {
        var view = Array.AsReadOnly(new int[] { 237, x });
        GC.Collect();
        return view[1];
    }

    public static int IteratorAlive(int x)
    {
        var iterator = new int[] { x, 97 }.GetEnumerator();
        GC.Collect();
        return iterator.MoveNext() ? (int)iterator.Current : 313;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int PrimeReadOnly() => Array.AsReadOnly(new int[0]).Count;

    public static int CachedReadOnly(int x)
    {
        int before = PrimeReadOnly();
        GC.Collect();
        return x + before + Array.AsReadOnly(new int[0]).Count;
    }

    // BitArray and List<T> use the same runtime kinds with tagged handles.
    public static int TaggedOwners(int x)
    {
        var bitSet = new BitArray(1);
        bitSet[0] = x < 0;
        var iterator = bitSet.GetEnumerator();
        var view = new List<int> { x }.AsReadOnly();
        GC.Collect();
        return view[0] ^ (iterator.MoveNext() && (bool)iterator.Current ? 17 : 3);
    }

    public static int MatrixIterator(int x)
    {
        var data = new int[2, 3];
        data[0, 0] = x;
        var iterator = data.GetEnumerator();
        data = null;
        GC.Collect();
        return iterator.MoveNext() ? (int)iterator.Current : 41;
    }

    public static int MatrixAlive(int x)
    {
        var data = new int[2, 3];
        data[1, 2] = x;
        GC.Collect();
        return data[1, 2];
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<int[]> Temporary(int x) =>
        new WeakReference<int[]>(new int[] { x });

    // The first wide payload and the first managed array may have identical
    // numeric ids. Neither a live wide matrix nor its cursor owns a GC array.
    public static int SignedWide(int x)
    {
        var dead = Temporary(x);
        var data = new long[1, 2];
        data[0, 1] = (long)x << 19;
        GC.Collect();
        return dead.TryGetTarget(out _) ? 13 : (int)(data[0, 1] >> 19);
    }

    public static int UnsignedWideIterator(int x)
    {
        var dead = Temporary(x);
        var data = new ulong[2, 1];
        data[0, 0] = (ulong)(uint)x << 31;
        var iterator = data.GetEnumerator();
        data = null;
        GC.Collect();
        if (dead.TryGetTarget(out _)) return 17;
        return iterator.MoveNext() ? (int)((ulong)iterator.Current >> 31) : 19;
    }
}

// Only the native inspection test checks VM payload counters. Platform GC
// heap size includes unrelated allocations and is not a differential oracle.
public static class SingleRootInspection
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Fault(int x) => 13 / (x == 0 ? 1 : 0);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool MeasureFilter(ref int during)
    {
        during = (int)GC.GetTotalMemory(true);
        return true;
    }

    // Only the interrupted operand stack owns the array during first-pass
    // filter execution. Unwinding to the handler discards that stack.
    public static int Interrupted(int x)
    {
        int before = (int)GC.GetTotalMemory(true);
        int during = 0;
        try
        {
            return (int)((new float[(x & 31) + 1])[0] += Fault(x | 1));
        }
        catch (DivideByZeroException) when (MeasureFilter(ref during))
        {
            return before == (int)GC.GetTotalMemory(true) ? during - before : -1;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int FaultWithViews(int x, ref int cleanup)
    {
        int count = (x & 31) + 1;
        var segment = new ArraySegment<int>(new int[count]);
        segment[0] = x;
        var cursor = segment.GetEnumerator();
        segment = default;
        var matrix = new int[count, 2];
        matrix[0, 1] = ~x;
        try
        {
            return Fault(x | 1);
        }
        finally
        {
            GC.Collect();
            cleanup = cursor.MoveNext() ? cursor.Current ^ matrix[0, 1] : 0;
        }
    }

    public static int InterruptedViews(int x)
    {
        int before = (int)GC.GetTotalMemory(true);
        int during = 0, cleanup = 0;
        try
        {
            return FaultWithViews(x, ref cleanup);
        }
        catch (DivideByZeroException) when (MeasureFilter(ref during))
        {
            int after = (int)GC.GetTotalMemory(true);
            return before == after && cleanup == -1 ? during - before : -1;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Measure(int x)
    {
        Span<float> data = new float[(x & 31) + 1];
        data[0] = x & 127;
        int bytes = (int)GC.GetTotalMemory(true);
        return bytes + (int)data[0] - (x & 127);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Matrix(int x)
    {
        var matrix = new int[(x & 31) + 1, 3];
        matrix[0, 1] = x;
        int bytes = (int)GC.GetTotalMemory(true);
        return bytes + matrix[0, 1] - x;
    }

    public static int MatrixRelease(int x)
    {
        int before = (int)GC.GetTotalMemory(true);
        int during = Matrix(x);
        int after = (int)GC.GetTotalMemory(true);
        return before == after ? during - before : -1;
    }

    public static int Release(int x)
    {
        int before = (int)GC.GetTotalMemory(true);
        int during = Measure(x);
        int after = (int)GC.GetTotalMemory(true);
        return before == after ? during - before : -1;
    }
}
