using System;
using System.Collections;

public static class ArrayList32Cases
{
    private static int Fold(ArrayList a)
    {
        int h = a.Count;
        for (int i = 0; i < a.Count; i++)
            h = unchecked(17 * h + (a[i] == null ? 37 : (int)a[i]));
        return h;
    }

    public static int Construct(int x)
    {
        var values = new ArrayList();
        int h = values.Capacity;
        h = h * 11 + values.Add(x);
        h = h * 13 + values.Add(17);
        values.Insert(1, -3);
        values[2] = 51;
        var copy = new ArrayList(values);
        values.Clear();
        GC.Collect();
        return unchecked(Fold(copy) + 3 * values.Capacity + copy.Capacity + h * 31);
    }

    public static int Growth(int x)
    {
        var values = new ArrayList(1);
        values.AddRange(new object[] { 17, x, 3 });
        int h = values.Capacity;
        values.InsertRange(1, values);
        h += values.Capacity * 17;
        values.Capacity = 13;
        values.TrimToSize();
        return unchecked(h + values.Capacity * 7 + Fold(values));
    }

    public static int Ranges(int x)
    {
        var values = new ArrayList(new object[] { x, 19, 7, 3, 4 });
        var view = values.GetRange(1, 3);
        view[0] = x;
        view.Insert(2, 91);
        view.RemoveAt(1);
        view.SetRange(1, new ArrayList { 3, 8 });
        int h = unchecked(Fold(values) + 11 * Fold(view));
        values.Add(17);
        try { h += view.Count; }
        catch (InvalidOperationException) { h ^= 913; }
        return h;
    }

    public static int Remove(int x)
    {
        var a = ArrayList.Repeat(x, 6);
        a.Insert(0, 9);
        a.Remove(x);
        a.Remove(37);
        a.RemoveAt(2);
        a.RemoveRange(1, 2);
        return unchecked(Fold(a) + a.Capacity * 31);
    }

    public static int Search(int x)
    {
        var a = new ArrayList { 9, x, 7, x, 11 };
        return (a.Contains(x) ? 1 : 0) + 3 * a.IndexOf(x) + 5 * a.IndexOf(x, 2) +
            7 * a.IndexOf(x, 4, 1) + 11 * a.LastIndexOf(x) + 13 * a.LastIndexOf(x, 2) +
            17 * a.LastIndexOf(x, 4, 1);
    }

    public static int Ordering(int x)
    {
        var a = new ArrayList { 7, x, -3, 19, 11 };
        a.Reverse();
        a.Reverse(1, 3);
        int h = Fold(a);
        a.Sort();
        a.Sort(null);
        a.Sort(1, 3, null);
        return unchecked(h + 11 * Fold(a) + 3 * a.BinarySearch(x) + 7 * a.BinarySearch(9, null) +
            13 * a.BinarySearch(1, 3, x, null));
    }

    public static int Copy(int x)
    {
        var a = new ArrayList { 7, x, -3 };
        var dst = new object[8];
        a.CopyTo(dst);
        a.CopyTo(dst, 3);
        a.CopyTo(1, dst, 6, 2);
        var copy = a.ToArray();
        a.Clear();
        GC.Collect();
        return unchecked((int)copy[1] + (int)dst[1] * 7 + (int)dst[4] * 13 + (int)dst[6] * 17 + (int)dst[7]);
    }

    public static int CloneBoxes(int x)
    {
        object boxed = x;
        var a = new ArrayList { boxed, null, x };
        var b = (ArrayList)a.Clone();
        a[0] = 91;
        GC.Collect();
        int h = (b[0] == boxed ? 1 : 0) + (b[0] == b[2] ? 2 : 0);
        if (b.Contains(null)) h += 4;
        if (b.Contains(x)) h += 8;
        return unchecked(h + Fold(a) * 31 + Fold(b));
    }

    public static int Enumeration(int x)
    {
        var a = new ArrayList { 3, x, 9, 14 };
        var it = a.GetEnumerator(1, 2);
        int h = 0;
        try { _ = it.Current; }
        catch (InvalidOperationException) { h += 1; }
        while (it.MoveNext()) h = unchecked(h * 17 + (int)it.Current);
        it.Reset();
        GC.Collect();
        if (it.MoveNext()) h = unchecked(h * 7 + (int)it.Current);
        a[0] = x;
        try { _ = it.MoveNext(); }
        catch (InvalidOperationException) { h ^= 317; }
        return h;
    }

    public static int IterationAfterRemoval(int x)
    {
        var a = new ArrayList { x };
        var it = a.GetEnumerator();
        if (!it.MoveNext()) return -1;
        a.Clear();
        GC.Collect();
        int h = (int)it.Current;
        try { it.Reset(); }
        catch (InvalidOperationException) { h ^= 17; }
        return h;
    }

    public static int Wrappers(int x)
    {
        var values = new ArrayList { 9, x };
        var fixedList = ArrayList.FixedSize(values);
        var readOnly = ArrayList.ReadOnly(values);
        var sync = ArrayList.Synchronized(values);
        int h = (readOnly.IsReadOnly ? 1 : 0) + (fixedList.IsFixedSize ? 2 : 0) +
            (sync.IsSynchronized ? 4 : 0) + (values.SyncRoot == sync.SyncRoot ? 8 : 0);
        fixedList[0] = x;
        sync.Add(13);
        try { fixedList.Add(7); }
        catch (NotSupportedException) { h += 16; }
        try { readOnly[0] = 13; }
        catch (NotSupportedException) { h += 32; }
        return unchecked(h + Fold(readOnly) + Fold(fixedList) * 3 + Fold(sync) * 5);
    }

    public static int InterfaceWrappers(int x)
    {
        IList values = new ArrayList { 7, x };
        var fixedList = ArrayList.FixedSize(values);
        var readOnly = ArrayList.ReadOnly(values);
        var sync = ArrayList.Synchronized(values);
        var adapter = ArrayList.Adapter(values);
        int h = (fixedList.IsFixedSize ? 1 : 0) + (readOnly.IsReadOnly ? 2 : 0) +
            (sync.IsSynchronized ? 4 : 0) + (values.SyncRoot == sync.SyncRoot ? 8 : 0);
        fixedList[0] = 29;
        sync.Add(99);
        adapter.Insert(1, 23);
        if (values.Contains(29)) h += 16;
        h += 7 * values.IndexOf(x);
        values.RemoveAt(1);
        values.Insert(2, x);
        values.Remove(99);
        return unchecked(h + (int)readOnly[0] + sync.Count + 31 * Fold(adapter));
    }

    public static int Invalid(int x)
    {
        var a = new ArrayList { x, 3 };
        int h = 0;
        try { _ = new ArrayList(-1); }
        catch (ArgumentOutOfRangeException) { h += 1; }
        try { a.Capacity = 1; }
        catch (ArgumentOutOfRangeException) { h += 2; }
        try { a.AddRange(null); }
        catch (ArgumentNullException) { h += 4; }
        try { a.RemoveRange(1, 2); }
        catch (ArgumentException) { h += 8; }
        try { _ = a[2]; }
        catch (ArgumentOutOfRangeException) { h += 16; }
        return unchecked(h + Fold(a));
    }

    public static int TypedCopies(int x)
    {
        var a = new ArrayList { 19, x, 11 };
        var values = (int[])a.ToArray(typeof(int));
        int[] dst = new int[5];
        a.CopyTo(dst, 2);
        a.Clear();
        GC.Collect();
        return unchecked(values[0] + values[1] * 13 + values[2] + dst[3] * 31);
    }

    public static int Interleaved(int x)
    {
        var a = new ArrayList { 8, x, 7 };
        var b = a.GetRange(1, 2);
        var c = b.GetRange(0, 1);
        c.Add(19);
        c[0] = 37;
        int h = unchecked(Fold(a) + Fold(b) * 3 + Fold(c) * 5);
        b.RemoveAt(0);
        try { _ = c.Count; }
        catch (InvalidOperationException) { h ^= 29; }
        return unchecked(h + Fold(a) + Fold(b));
    }

    public static int EnumeratorSharing(int x)
    {
        var a = new ArrayList { x, 41 };
        var first = a.GetEnumerator();
        var second = first;
        int h = 0;
        if (first.MoveNext()) h = (int)second.Current;
        if (second.MoveNext()) h = unchecked(h * 31 + (int)first.Current);
        if (first.MoveNext()) h += 7;
        try { _ = second.Current; }
        catch (InvalidOperationException) { h ^= 173; }
        return h;
    }

    public static int InterfaceEdges(int x)
    {
        IList a = new ArrayList { 13, x };
        var b = new object[4];
        a.CopyTo(b, 1);
        var sync = ArrayList.Synchronized(a);
        bool shared = a.SyncRoot == sync.SyncRoot;
        a.Clear();
        return unchecked((int)b[1] + (int)b[2] * 19 + sync.Count + (shared ? 29 : 0));
    }

    public static int RepeatAndTrim(int x)
    {
        var values = ArrayList.Repeat(x, 3);
        int h = values.Capacity + (values[0] == values[2] ? 19 : 0);
        values.Clear();
        values.TrimToSize();
        h = unchecked(h * 13 + values.Capacity);
        values.Capacity = 0;
        values.Add(x);
        return unchecked(h + values.Capacity + Fold(values));
    }

    public static int BoxedValues(int x)
    {
        var a = new ArrayList { null, x, 8, -11, x };
        a.Sort();
        int h = unchecked(Fold(a) + 17 * a.IndexOf(null) + 29 * a.BinarySearch(null));
        a.Reverse();
        return unchecked(h * 7 + Fold(a));
    }

    public static int FrozenView(int x)
    {
        var a = new ArrayList { 3, x };
        var read = ArrayList.ReadOnly(a);
        var fixedList = ArrayList.FixedSize(a);
        int h = (read.IsFixedSize ? 1 : 0) + (fixedList.IsReadOnly ? 2 : 0);
        try { read.Reverse(); }
        catch (NotSupportedException) { h += 4; }
        try { fixedList.RemoveAt(0); }
        catch (NotSupportedException) { h += 8; }
        fixedList.SetRange(1, new ArrayList { 31 });
        a.Add(x);
        GC.Collect();
        return unchecked(h + Fold(read) + 7 * Fold(fixedList));
    }

    public static int Invalidated(int x)
    {
        var a = new ArrayList { x, 5 };
        var it = a.GetEnumerator();
        int h = 0;
        a.Capacity = 15;
        if (it.MoveNext()) h = (int)it.Current;
        a[0] = x;
        try { _ = it.MoveNext(); }
        catch (InvalidOperationException) { h ^= 317; }
        return h;
    }

    public static int Foreach(int x)
    {
        var a = new ArrayList { 9, x, 17 };
        int h = 0;
        foreach (int item in a) h = unchecked(h * 11 + item);
        IList view = ArrayList.ReadOnly((IList)a);
        var e = view.GetEnumerator();
        while (e.MoveNext()) h = unchecked(h * 13 + (int)e.Current);
        return h;
    }

    public static int EqualKeyIdentity(int x)
    {
        var a = new ArrayList();
        object first = x;
        object last = x;
        a.Add(first);
        for (int i = 0; i < 26; ++i) a.Add(x);
        a.Add(last);
        a.Sort();
        GC.Collect();
        int h = 0;
        for (int i = 0; i < a.Count; ++i)
        {
            if (a[i] == first) h += i * 17;
            if (a[i] == last) h += i * 31;
        }
        return unchecked(h + x);
    }
}
