using System;
using System.Buffers;

internal sealed class ArrayBackedManager : MemoryManager<int>
{
    public int[] Data;
    public int Pins;
    public int Releases;
    public int Disposals;

    public ArrayBackedManager(int length)
    {
        Data = new int[length];
    }

    public override Span<int> GetSpan() => Data.AsSpan();

    public override MemoryHandle Pin(int elementIndex = 0)
    {
        var part = new Memory<int>(Data).Slice(elementIndex);
        Pins += elementIndex + 1;
        return part.Pin();
    }

    public override void Unpin() => Releases++;
    protected override void Dispose(bool disposing) => Disposals += disposing ? 1 : 7;

    public void InvokeDispose(int mode) => Dispose(mode < 0);

    public int Prefix(int length) => CreateMemory(length).Length;
    public int Window(int offset, int length) => CreateMemory(offset, length).Length;
    public int Materialize(int offset, int length) => CreateMemory(offset, length).Span.Length;

    public int TryArray()
    {
        var segment = new ArraySegment<int>(Data, 1, 2);
        if (base.TryGetArray(out segment)) return -1;
        if (segment.Array != null || segment.Offset != 0 || segment.Count != 0) return -2;
        return 1;
    }
}

public static unsafe class MemoryManagerCases
{
    public static int Views(int x)
    {
        var manager = new ArrayBackedManager(5);
        MemoryManager<int> baseView = manager;
        IMemoryOwner<int> owner = manager;
        var first = baseView.Memory;
        var second = owner.Memory;
        baseView.GetSpan()[2] = x;
        if (first.Length != 5 || second.Length != 5) return -1;
        first.Span[2] ^= 37;
        if (second.Span[2] != manager.Data[2]) return -2;
        return unchecked(manager.Data[2] + 7 * second.Slice(1, 3).Span[1]);
    }

    public static int ManagerSlices(int x)
    {
        var manager = new ArrayBackedManager(6);
        var whole = manager.Memory;
        manager.Data = new int[6];
        manager.Data[2] = x;
        GC.Collect();
        var tail = whole.Slice(2);
        if (tail.Span[0] != x) return -1;
        tail.Span[0] ^= 73;
        MemoryHandle pin = whole.Slice(1).Pin();
        int count = manager.Pins;
        if (pin.Pointer == null || count != 2) return -2;
        pin.Dispose();
        return unchecked(manager.Data[2] + 7 * count);
    }

    public static int OnlyMemory(int x)
    {
        var part = new ArrayBackedManager(4).Memory.Slice(1, 2);
        part.Span[0] = x;
        GC.Collect();
        return part.Span[0] ^ part.Length;
    }

    public static int Pins(int x)
    {
        var manager = new ArrayBackedManager(6);
        MemoryManager<int> baseView = manager;
        IPinnable pinnable = manager;
        int index = x & 3;
        MemoryHandle first = baseView.Pin(index);
        MemoryHandle second = pinnable.Pin(index);
        if (first.Pointer == null || first.Pointer != second.Pointer) return -1;
        first.Dispose();
        baseView.Unpin();
        if (first.Pointer != null || second.Pointer == null) return -2;
        second.Dispose();
        pinnable.Unpin();
        return manager.Pins + manager.Releases * 17;
    }

    public static int PinBounds(int x)
    {
        var manager = new ArrayBackedManager(4);
        IPinnable pinnable = manager;
        MemoryManager<int> baseView = manager;
        int mask = 0;
        try { pinnable.Pin(-1); }
        catch (ArgumentOutOfRangeException) { mask |= 1; }
        try { baseView.Pin(5); }
        catch (ArgumentOutOfRangeException) { mask |= 2; }
        if (manager.Pins != 0) return -1;
        MemoryHandle end = pinnable.Pin(4);
        if (end.Pointer != null) mask |= 4;
        end.Dispose();
        pinnable.Unpin();
        return x ^ (mask + 17 * manager.Pins + 31 * manager.Releases);
    }

    public static int ProtectedMembers(int x)
    {
        var manager = new ArrayBackedManager(6);
        int prefix = manager.Prefix(x & 3);
        int window = manager.Window(1, 3);
        manager.InvokeDispose(x);
        manager.InvokeDispose(-1);
        return prefix + 7 * window + 19 * manager.TryArray() + 31 * manager.Disposals;
    }

    public static int Bounds(int x)
    {
        var manager = new ArrayBackedManager(4);
        int mask = 0;
        try { mask += manager.Prefix(-1); }
        catch (ArgumentOutOfRangeException) { mask |= 1; }
        try { mask += manager.Window(-1, 1); }
        catch (ArgumentOutOfRangeException) { mask |= 2; }
        try { mask += manager.Window(0, int.MinValue); }
        catch (ArgumentOutOfRangeException) { mask |= 4; }
        // A manager can describe an unmaterialized region. Its length is
        // available before a subsequent Span access checks the backing buffer.
        if (manager.Prefix(9) == 9 && manager.Window(5, 2) == 2) mask |= 8;
        try { mask += manager.Materialize(5, 2); }
        catch (ArgumentOutOfRangeException) { mask |= 16; }
        return x ^ mask;
    }

    public static int NullInterfaces(int x)
    {
        IMemoryOwner<int> owner = null;
        IPinnable pinnable = null;
        int mask = 0;
        try { mask += owner.Memory.Length; }
        catch (NullReferenceException) { mask |= 1; }
        try { pinnable.Pin(0); }
        catch (NullReferenceException) { mask |= 2; }
        try { pinnable.Unpin(); }
        catch (NullReferenceException) { mask |= 4; }
        return x ^ mask;
    }
}
