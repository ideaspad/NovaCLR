using System;
using System.Collections;
using System.Collections.Specialized;

public static class BitSet32Cases
{
    public static int Resize(int x)
    {
        var b = new BitArray(65, true);
        b[32] = x != 0;
        b.Set(2, false);
        b.Length = 34;
        b.Length = 68;
        return b.Count + b.Length + (b.Get(2) ? 1 : 0) + (b[32] ? 2 : 0) +
               (b.Get(33) ? 4 : 0) + (b[34] ? 8 : 0) + (b[64] ? 16 : 0);
    }

    public static int Flags(int x)
    {
        var bits = new BitArray(x & 63);
        int n = bits.HasAllSet() ? 1 : 0;
        bits.SetAll(true);
        if (bits.HasAnySet()) n += 10;
        if (bits.HasAllSet()) n += 20;
        if (bits.Not().HasAnySet()) n += 40;
        if (bits.IsReadOnly || bits.IsSynchronized || bits.SyncRoot != bits) n += 80;
        return n;
    }

    public static int Logical(int x)
    {
        var a = new BitArray(new int[] { x, 0x71000, -1 });
        var b = new BitArray(a);
        b.Not().LeftShift(5);
        var c = (BitArray)a.Clone();
        var d = a.Xor(b).RightShift(2).And(c).Or(b);
        var dest = new int[5];
        d.CopyTo(dest, 1);
        return dest[1] ^ dest[2] ^ dest[3] ^ (a == d ? 128 : 0);
    }

    public static int Truncate(int x)
    {
        var a = new BitArray(new byte[] { (byte)x, 90, 97 });
        a.Length = 19;
        a.Not();
        byte[] copy = new byte[4];
        a.CopyTo(copy, 1);
        return copy[1] + 256 * copy[2] + 65536 * copy[3];
    }

    public static int BooleanArray(int x)
    {
        var a = new BitArray(new bool[] { x > 0, x < 0, true });
        bool[] dest = new bool[5];
        a.CopyTo(dest, 2);
        return (dest[2] ? 1 : 0) + (dest[3] ? 2 : 0) + (dest[4] ? 4 : 0);
    }

    public static int Edges(int x)
    {
        int n = 0;
        var a = new BitArray(2);
        try { a.RightShift(-1); } catch (ArgumentOutOfRangeException) { n += 1; }
        try { a.Set(-1, true); } catch (ArgumentOutOfRangeException) { n += 2; }
        try { a.Get(2); } catch (ArgumentOutOfRangeException) { n += 4; }
        try { a.And(new BitArray(4)); } catch (ArgumentException) { n += 8; }
        try { a.Length = -1; } catch (ArgumentOutOfRangeException) { n += 16; }
        try { a.CopyTo(new byte[0], 0); } catch (ArgumentException) { n += 32; }
        try { a.Xor(null); } catch (ArgumentNullException) { n += 64; }
        return n + x;
    }

    public static int BitCursor(int x)
    {
        var bits = new BitArray(3);
        bits[0] = x >= 0;
        var it = bits.GetEnumerator();
        int n = 0;
        while (it.MoveNext()) n = n * 2 + ((bool)it.Current ? 1 : 0);
        it.Reset();
        it.MoveNext();
        bits.LeftShift(0);
        try { it.MoveNext(); } catch (InvalidOperationException) { n += 10; }
        return n;
    }

    public static int Masks(int x)
    {
        int a = BitVector32.CreateMask();
        int b = BitVector32.CreateMask(a);
        var v = new BitVector32(x);
        v[b] = !v[a];
        var copy = new BitVector32(v);
        copy[a | b] = true;
        return v.Data ^ (copy[a | b] ? 4 : 0) ^ (v.Equals(copy) ? 32 : 0);
    }

    public static int Sections(int x)
    {
        var a = BitVector32.CreateSection(5);
        var b = BitVector32.CreateSection(31, a);
        var c = BitVector32.CreateSection(257, b);
        BitVector32 v = default;
        v[a] = x;
        v[b] = x >> 1;
        v[c] = ~x;
        return v[a] + v[b] + v[c] + v.Data + c.Offset + c.Mask;
    }

    public static int SectionEquality(int x)
    {
        var a = BitVector32.CreateSection(3);
        var b = BitVector32.CreateSection(2);
        var c = BitVector32.CreateSection(2, b);
        return x + (a.Equals(b) ? 1 : 0) + (a == b ? 10 : 0) + (a != c ? 20 : 0)
            + (a.Equals((object)x) ? 40 : 0) + (new BitVector32(x).Equals((object)x) ? 80 : 0);
    }

    public static int VectorText(int x)
    {
        var v = new BitVector32(x);
        var section = BitVector32.CreateSection(255, BitVector32.CreateSection(8));
        string s = BitVector32.ToString(v);
        string t = BitVector32.Section.ToString(section);
        return s.Length + t.Length + s[16] + t[12] + (v.ToString() == s ? 10 : 0)
             + (section.ToString() == t ? 20 : 0) + v.GetHashCode();
    }

    public static int SectionEdges(int x)
    {
        int n = 0;
        try { BitVector32.CreateMask(int.MinValue); } catch (InvalidOperationException) { n += 1; }
        try { BitVector32.CreateSection(0); } catch (ArgumentException) { n += 2; }
        var s = BitVector32.CreateSection(32767);
        s = BitVector32.CreateSection(32767, s);
        s = BitVector32.CreateSection(7, s);
        var v = new BitVector32(x);
        v[s] = 7;
        try { BitVector32.CreateSection(1, s); } catch (InvalidOperationException) { n += 4; }
        return v[s] * 10 + n + BitVector32.CreateMask(0);
    }

    public static int QueueBasic(int x)
    {
        var queue = new Queue(1, 1.5f);
        queue.Enqueue(x);
        queue.Enqueue(null);
        queue.Enqueue(10);
        int n = (int)queue.Peek() + (int)queue.Dequeue() + (queue.Contains(null) ? 1 : 0);
        queue.TrimToSize();
        var copy = (Queue)queue.Clone();
        queue.Clear();
        return n + queue.Count + copy.Count + (int)copy.ToArray()[1];
    }

    public static int QueueView(int x)
    {
        var q = new Queue();
        var sync = Queue.Synchronized(q);
        q.Enqueue(x);
        sync.Enqueue(8);
        var dest = new object[4];
        q.CopyTo(dest, 2);
        return q.Count + (int)sync.Dequeue() + (int)dest[3] + (q.SyncRoot == sync.SyncRoot ? 4 : 0)
            + (sync.IsSynchronized ? 2 : 0) + (q.IsSynchronized ? 1 : 0);
    }

    public static int StackBasic(int x)
    {
        var s = new Stack(2);
        s.Push(6);
        s.Push(x);
        int n = (int)s.Peek() + (s.Contains(6) ? 1 : 0);
        var copy = (Stack)s.Clone();
        s.Pop();
        s.Push(null);
        n += s.Count + (s.Contains(null) ? 4 : 0);
        s.Clear();
        return n + s.Count + (int)copy.Pop() + (int)copy.ToArray()[0];
    }

    public static int StackView(int x)
    {
        var s = new Stack();
        var sync = Stack.Synchronized(s);
        s.Push(x);
        sync.Push(7);
        var dest = new object[3];
        sync.CopyTo(dest, 1);
        return s.Count + (int)sync.Pop() + (int)dest[2] + (s.SyncRoot == sync.SyncRoot ? 4 : 0)
            + (sync.IsSynchronized ? 2 : 0) + (s.IsSynchronized ? 1 : 0);
    }

    public static int Sequence(int x)
    {
        var q = new Queue(new object[] { 1, x, 2 });
        var s = new Stack(q);
        var r = new Queue(s);
        var it = r.GetEnumerator();
        int n = 0;
        while (it.MoveNext()) n = n * 11 + (int)it.Current;
        var it2 = s.GetEnumerator();
        it2.MoveNext();
        s.Pop();
        try { it2.Reset(); } catch (InvalidOperationException) { n += 10; }
        return n + (int)it2.Current;
    }

    public static int SequenceEdges(int x)
    {
        int n = 0;
        var q = new Queue(0);
        var s = new Stack(new object[0]);
        try { s.Peek(); } catch (InvalidOperationException) { n += 1; }
        try { s.Pop(); } catch (InvalidOperationException) { n += 2; }
        try { q.Dequeue(); } catch (InvalidOperationException) { n += 4; }
        try { q.Peek(); } catch (InvalidOperationException) { n += 8; }
        try { new Queue(2, 0.5f); } catch (ArgumentOutOfRangeException) { n += 16; }
        try { new Stack(-1); } catch (ArgumentOutOfRangeException) { n += 32; }
        try { Stack.Synchronized(null); } catch (ArgumentNullException) { n += 64; }
        return n + x;
    }

    public static int Boxes(int x)
    {
        var v = new BitVector32(x);
        var s = BitVector32.CreateSection(127);
        object value = v;
        object section = s;
        v[5] = true;
        var copy = (BitVector32)value;
        var part = (BitVector32.Section)section;
        return copy.Data + (value is BitVector32 ? 1 : 0) + (section is BitVector32 ? 2 : 0)
            + (s.Equals(section) ? 4 : 0) + (copy.Equals(value) ? 8 : 0) +
            (part.GetHashCode() == s.GetHashCode() ? 16 : 0);
    }

    public static int PackedCrossings(int x)
    {
        var bits = new BitArray(new int[] { x, ~x, x | 3, -1 });
        bits.Length = 105;
        var output = new int[4];
        int n = 0;
        for (int shift = 0; shift < 144; shift += 8)
        {
            var left = new BitArray(bits).LeftShift(shift);
            var right = new BitArray(bits).RightShift(shift);
            left.Xor(right).CopyTo(output, 0);
            for (int i = 0; i < 4; i++) n = n * 31 + output[i];
        }
        return n;
    }

    public static int PrimitiveCopy(int x)
    {
        var stack = new Stack(new int[] { 7, x, 9 });
        var queue = new Queue(new BitArray(new bool[] { x >= 0, x == 0 }));
        var numbers = new int[4];
        var booleans = new bool[3];
        stack.CopyTo(numbers, 1);
        queue.CopyTo(booleans, 1);
        return numbers[1] * 10 + numbers[2] + numbers[3] +
            (booleans[1] ? 1 : 0) + (booleans[2] ? 2 : 0);
    }

    public static int CursorChanges(int x)
    {
        var queue = new Queue(new object[] { x, 1 });
        var it = queue.GetEnumerator();
        it.MoveNext();
        queue.TrimToSize();
        int n = (int)it.Current;
        try { it.MoveNext(); } catch (InvalidOperationException) { n += 1; }
        var bits = new BitArray(2, true);
        it = bits.GetEnumerator();
        try { _ = it.Current; } catch (InvalidOperationException) { n += 2; }
        it.MoveNext();
        bits.Length = bits.Length;
        try { it.Reset(); } catch (InvalidOperationException) { n += 4; }
        return n;
    }

    public static int Roots(int x)
    {
        var q = Queue.Synchronized(new Queue());
        var s = Stack.Synchronized(new Stack());
        var obj = new object();
        q.Enqueue(obj);
        s.Push(x);
        var c = (Queue)q.Clone();
        var t = (Stack)s.Clone();
        q.Clear();
        s.Clear();
        GC.Collect();
        return (int)t.Peek() + (c.Peek() == obj ? 1 : 0) + (c.IsSynchronized ? 2 : 0)
            + (t.IsSynchronized ? 4 : 0) + (c.SyncRoot != q.SyncRoot ? 8 : 0);
    }

    public static int ArgumentEdges(int x)
    {
        int n = 0;
        try { new BitArray((bool[])null); } catch (ArgumentNullException) { n += 1; }
        try { new BitArray((BitArray)null); } catch (ArgumentNullException) { n += 2; }
        try { new BitArray(-1, true); } catch (ArgumentOutOfRangeException) { n += 4; }
        try { new BitArray(12).CopyTo(new object[12], 0); } catch (ArgumentException) { n += 8; }
        try { new Stack(null); } catch (ArgumentNullException) { n += 16; }
        try { new Queue(null); } catch (ArgumentNullException) { n += 32; }
        try { new Queue(1, float.NaN); } catch (ArgumentOutOfRangeException) { n += 64; }
        try { BitVector32.CreateSection(-1); } catch (ArgumentOutOfRangeException) { n += 128; }
        return n + x;
    }

    public static int VectorDefaults(int x)
    {
        BitVector32 v = default;
        BitVector32.Section s = default;
        var v2 = new BitVector32(x);
        v[s] = x;
        var t = BitVector32.CreateSection(5, s);
        v[t] = 17;
        return (v2[0] ? 1 : 0) + (v[s] == 0 ? 10 : 0) + v[t] + BitVector32.CreateMask(x | 1);
    }

    public static int StringAndNull(int x)
    {
        var queue = new Queue();
        var stack = new Stack();
        string text = "hello" + x.ToString();
        queue.Enqueue(text);
        stack.Push(null);
        stack.Push(text);
        GC.Collect();
        return (queue.Contains("hello" + x.ToString()) ? 1 : 0) + (queue.Contains(null) ? 2 : 0)
             + (stack.Contains(null) ? 4 : 0) + (stack.Peek() == queue.Peek() ? 8 : 0);
    }
}
