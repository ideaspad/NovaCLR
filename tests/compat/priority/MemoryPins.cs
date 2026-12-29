using System;
using System.Buffers;

public static unsafe class MemoryPinCases
{
    public static int ArraySlices(int x)
    {
        int[] data = new int[6];
        int offset = x & 3;
        Memory<int> part = new Memory<int>(data, offset, 2);
        ReadOnlyMemory<int> same = new ReadOnlyMemory<int>(data, offset, 0);
        MemoryHandle first = part.Pin();
        MemoryHandle second = same.Pin();
        MemoryHandle next = part.Slice(1).Pin();
        int flags = first.Pointer != null ? 1 : 0;
        if (first.Pointer == second.Pointer) flags |= 2;
        if (first.Pointer != next.Pointer) flags |= 4;
        first.Dispose();
        if (first.Pointer == null && second.Pointer != null) flags |= 8;
        second.Dispose();
        next.Dispose();
        first.Dispose();
        return flags ^ x;
    }

    public static int NullAndEmpty(int x)
    {
        Memory<int> empty = Memory<int>.Empty;
        ReadOnlyMemory<char> none = default;
        MemoryHandle handle = default;
        MemoryHandle a = empty.Pin();
        MemoryHandle b = none.Pin();
        MemoryHandle c = new Memory<int>(new int[0]).Pin();
        int flags = handle.Pointer == null ? 1 : 0;
        if (a.Pointer == null && b.Pointer == null) flags |= 2;
        if (c.Pointer != null) flags |= 4;
        a.Dispose();
        b.Dispose();
        c.Dispose();
        handle.Dispose();
        return flags ^ x;
    }

    public static int CharacterViews(int x)
    {
        int offset = x & 1;
        char[] a = new char[3];
        MemoryHandle part = new Memory<char>(a, offset, 1).Pin();
        MemoryHandle same = new ReadOnlyMemory<char>(a, offset, 2).Pin();
        MemoryHandle text = "aβc".AsMemory(offset).Pin();
        MemoryHandle copy = "aβc".AsMemory().Slice(offset, 1).Pin();
        int flags = part.Pointer == same.Pointer ? 1 : 0;
        if (part.Pointer != text.Pointer) flags |= 2;
        if (text.Pointer == copy.Pointer && text.Pointer != null) flags |= 4;
        part.Dispose();
        same.Dispose();
        text.Dispose();
        copy.Dispose();
        return flags ^ x;
    }

    public static int ExplicitHandle(int x)
    {
        MemoryHandle zero = new MemoryHandle(null);
        MemoryHandle owner = new Memory<int>(new int[4]).Slice(x & 3).Pin();
        MemoryHandle borrow = new MemoryHandle(owner.Pointer);
        int flags = zero.Pointer == null ? 1 : 0;
        if (borrow.Pointer == owner.Pointer && borrow.Pointer != null) flags |= 2;
        borrow.Dispose();
        if (borrow.Pointer == null && owner.Pointer != null) flags |= 4;
        zero.Dispose();
        owner.Dispose();
        return flags ^ x;
    }

    public static int Collection(int x)
    {
        using MemoryHandle h = new Memory<int>(new int[4], x & 3, 1).Pin();
        GC.Collect();
        return h.Pointer != null ? ~x : x;
    }
}
