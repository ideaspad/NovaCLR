using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;

public static class SortedListMigration {
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static string MakeFresh(char c0, char c1, int salt) {
        int a = (salt & 7);
        int b = ((salt >> 3) & 7);
        char[] buf = new char[4];
        buf[0] = c0;
        buf[1] = c1;
        buf[2] = (char)('a' + a);
        buf[3] = (char)('0' + b);
        return new string(buf);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference PutIntString(SortedList<int, string> map, int key, char c0, char c1, int salt) {
        string s = MakeFresh(c0, c1, salt);
        map.Add(key, s);
        return new WeakReference(s);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference OverwriteIntString(SortedList<int, string> map, int index, char c0, char c1, int salt) {
        string s = MakeFresh(c0, c1, salt);
        map.SetValueAtIndex(index, s);
        return new WeakReference(s);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference PutStringInt(SortedList<string, int> map, char c0, char c1, int salt, int val) {
        string k = MakeFresh(c0, c1, salt);
        map.Add(k, val);
        return new WeakReference(k);
    }

    public static int IntIntBasicAndShift(int x) {
        int h = 17;
        var empty = new SortedList<int, int>();
        h = h * 31 + empty.Count;
        h = h * 31 + empty.Capacity;
        empty.Add(40, x + 4);
        empty.Add(10, x + 1);
        empty.Add(30, x + 3);
        empty.Add(20, x + 2);
        empty.Add(50, x + 5);
        empty.Add(15, x + 15);
        empty.Add(25, x + 25);
        empty.Add(35, x + 35);
        empty.Add(5, x + 50);
        h = h * 31 + empty.Count;
        h = h * 31 + empty.Capacity;
        for (int i = 0; i < empty.Count; i++) {
            h = h * 31 + empty.GetKeyAtIndex(i);
            h = h * 31 + empty.GetValueAtIndex(i);
        }
        empty[20] = x ^ 0x1234;
        empty[12] = x ^ 0x5678;
        empty.SetValueAtIndex(0, x + 99);
        h = h * 31 + empty[20];
        h = h * 31 + empty[12];
        h = h * 31 + (empty.ContainsKey(25) ? 1 : 0);
        h = h * 31 + (empty.ContainsKey(26) ? 1 : 0);
        h = h * 31 + (empty.ContainsValue(x ^ 0x1234) ? 1 : 0);
        h = h * 31 + (empty.ContainsValue(x ^ 0x7777) ? 1 : 0);
        h = h * 31 + empty.IndexOfKey(25);
        h = h * 31 + empty.IndexOfKey(26);
        h = h * 31 + empty.IndexOfValue(x ^ 0x5678);
        h = h * 31 + empty.IndexOfValue(x ^ 0x7777);
        int got = -777;
        bool ok = empty.TryGetValue(30, out got);
        h = h * 31 + (ok ? 1 : 0);
        h = h * 31 + got;
        bool miss = empty.TryGetValue(31, out got);
        h = h * 31 + (miss ? 1 : 0);
        h = h * 31 + got;
        h = h * 31 + (empty.Remove(20) ? 1 : 0);
        h = h * 31 + (empty.Remove(20) ? 1 : 0);
        empty.RemoveAt(2);
        h = h * 31 + empty.Count;
        empty.Capacity = 20;
        h = h * 31 + empty.Capacity;
        empty.TrimExcess();
        h = h * 31 + empty.Capacity;
        var sized = new SortedList<int, int>(10);
        for (int i = 0; i < 9; i++) sized.Add(100 - i * 3, x + i);
        sized.TrimExcess();
        h = h * 31 + sized.Capacity;
        sized.RemoveAt(0);
        sized.TrimExcess();
        h = h * 31 + sized.Capacity;
        sized.Clear();
        h = h * 31 + sized.Count;
        h = h * 31 + sized.Capacity;
        sized.Add(x, ~x);
        h = h * 31 + sized[x];
        return h;
    }

    public static int IntIntViews(int x) {
        int h = 23;
        var map = new SortedList<int, int>(4);
        map.Add(30, x + 3);
        map.Add(10, x + 1);
        map.Add(20, x + 2);
        IList<int> keys = map.Keys;
        IList<int> vals = map.Values;
        h = h * 31 + (object.ReferenceEquals(keys, map.Keys) ? 1 : 0);
        h = h * 31 + (object.ReferenceEquals(vals, map.Values) ? 1 : 0);
        h = h * 31 + (object.ReferenceEquals(keys, vals) ? 1 : 0);
        h = h * 31 + keys.Count;
        h = h * 31 + vals.Count;
        h = h * 31 + (keys.IsReadOnly ? 1 : 0);
        h = h * 31 + (vals.IsReadOnly ? 1 : 0);
        h = h * 31 + keys[0] + keys[1] * 3 + keys[2] * 5;
        h = h * 31 + vals[0] + vals[1] * 3 + vals[2] * 5;
        h = h * 31 + (keys.Contains(20) ? 1 : 0) + (keys.Contains(25) ? 2 : 0);
        h = h * 31 + (vals.Contains(x + 2) ? 1 : 0) + (vals.Contains(x + 9) ? 2 : 0);
        h = h * 31 + keys.IndexOf(30) + keys.IndexOf(99) * 3;
        h = h * 31 + vals.IndexOf(x + 3) + vals.IndexOf(x + 99) * 3;
        int[] dst = new int[5];
        dst[0] = 77;
        dst[4] = 88;
        keys.CopyTo(dst, 1);
        h = h * 31 + dst[0] + dst[1] + dst[2] + dst[3] + dst[4];
        vals.CopyTo(dst, 1);
        h = h * 31 + dst[1] + dst[2] + dst[3];
        map.Add(15, x + 15);
        map.RemoveAt(3);
        h = h * 31 + keys.Count + keys[1] + vals[1];
        try { keys.Add(40); h = h * 31 - 1; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { keys.Clear(); h = h * 31 - 2; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { keys.Insert(0, 1); h = h * 31 - 3; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { keys.Remove(10); h = h * 31 - 4; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { keys.RemoveAt(0); h = h * 31 - 5; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { keys[0] = 99; h = h * 31 - 6; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { vals.Add(40); h = h * 31 - 7; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { vals.Clear(); h = h * 31 - 8; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { vals.Insert(0, 1); h = h * 31 - 9; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { vals.Remove(x + 1); h = h * 31 - 10; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { vals.RemoveAt(0); h = h * 31 - 11; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { vals[0] = 99; h = h * 31 - 12; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { int _ = keys[9]; h = h * 31 - 13; } catch (ArgumentOutOfRangeException e) { h = h * 31 + (e.ParamName == "index" ? 7 : 0) + e.Message.Length; }
        try { int _ = vals[-1]; h = h * 31 - 14; } catch (ArgumentOutOfRangeException e) { h = h * 31 + (e.ParamName == "index" ? 7 : 0) + e.Message.Length; }
        return h;
    }

    public static int IntIntExceptions(int x) {
        int h = 29;
        try {
            var _ = new SortedList<int, int>(-1);
            h = h * 31 - 1;
        } catch (ArgumentOutOfRangeException e) {
            h = h * 31 + (e.ParamName == "capacity" ? 11 : 0) + e.Message.Length;
        }
        var map = new SortedList<int, int>();
        map.Add(x, 10);
        map.Add(x ^ 1, 20);
        try {
            map.Add(x, 30);
            h = h * 31 - 2;
        } catch (ArgumentException e) {
            h = h * 31 + (e.ParamName == "key" ? 13 : 0) + e.Message.Length;
        }
        try {
            int _ = map[x ^ 2];
            h = h * 31 - 3;
        } catch (KeyNotFoundException e) {
            h = h * 31 + e.Message.Length;
        }
        try {
            map.Capacity = 1;
            h = h * 31 - 4;
        } catch (ArgumentOutOfRangeException e) {
            h = h * 31 + (e.ParamName == "value" ? 17 : 0) + e.Message.Length;
        }
        try {
            int _ = map.GetKeyAtIndex(-1);
            h = h * 31 - 5;
        } catch (ArgumentOutOfRangeException e) {
            h = h * 31 + (e.ParamName == "index" ? 19 : 0) + e.Message.Length;
        }
        try {
            int _ = map.GetValueAtIndex(2);
            h = h * 31 - 6;
        } catch (ArgumentOutOfRangeException e) {
            h = h * 31 + (e.ParamName == "index" ? 23 : 0) + e.Message.Length;
        }
        try {
            map.SetValueAtIndex(2, 99);
            h = h * 31 - 7;
        } catch (ArgumentOutOfRangeException e) {
            h = h * 31 + (e.ParamName == "index" ? 29 : 0) + e.Message.Length;
        }
        try {
            map.RemoveAt(2);
            h = h * 31 - 8;
        } catch (ArgumentOutOfRangeException e) {
            h = h * 31 + (e.ParamName == "index" ? 31 : 0) + e.Message.Length;
        }
        SortedList<int, int> missing = null;
        try {
            missing.Add(1, 2);
            h = h * 31 - 9;
        } catch (NullReferenceException) {
            h = h * 31 + 37;
        }
        return h;
    }

    public static int IntStringBasicAndViews(int x) {
        int h = 37;
        var map = new SortedList<int, string>();
        map.Add(30, MakeFresh('c', 'x', x));
        map.Add(10, MakeFresh('a', 'x', x));
        map.Add(20, null);
        map.Add(40, MakeFresh('d', 'x', x));
        map.Add(15, MakeFresh('b', 'x', x));
        h = h * 31 + map.Count;
        h = h * 31 + map.Capacity;
        string probeA = MakeFresh('a', 'x', x);
        string probeZ = MakeFresh('z', 'z', x);
        h = h * 31 + (map.ContainsKey(15) ? 1 : 0);
        h = h * 31 + (map.ContainsValue(probeA) ? 1 : 0);
        h = h * 31 + (map.ContainsValue(null) ? 1 : 0);
        h = h * 31 + (map.ContainsValue(probeZ) ? 1 : 0);
        h = h * 31 + map.IndexOfKey(30);
        h = h * 31 + map.IndexOfValue(probeA);
        h = h * 31 + map.IndexOfValue(null);
        h = h * 31 + map.IndexOfValue(probeZ);
        string found = "sentinel";
        bool hit = map.TryGetValue(15, out found);
        h = h * 31 + (hit && found == MakeFresh('b', 'x', x) ? 1 : 0);
        bool miss = map.TryGetValue(99, out found);
        h = h * 31 + (!miss && found == null ? 1 : 0);
        map[20] = MakeFresh('m', 'x', x);
        map[25] = MakeFresh('n', 'x', x);
        h = h * 31 + map[20].Length + map.GetValueAtIndex(3).Length;
        IList<int> keys = map.Keys;
        IList<string> vals = map.Values;
        h = h * 31 + keys.Count + vals.Count;
        h = h * 31 + (keys.IsReadOnly ? 1 : 0) + (vals.IsReadOnly ? 2 : 0);
        h = h * 31 + keys[2] + vals[0].Length;
        h = h * 31 + (vals.Contains(probeA) ? 1 : 0) + vals.IndexOf(probeA);
        int[] kdst = new int[8];
        string[] vdst = new string[8];
        keys.CopyTo(kdst, 1);
        vals.CopyTo(vdst, 1);
        h = h * 31 + kdst[1] + kdst[2] + (vdst[1] == probeA ? 5 : 0);
        try { vals.Add("x"); h = h * 31 - 1; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { vals.Clear(); h = h * 31 - 2; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { vals[0] = "x"; h = h * 31 - 3; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { vals.Insert(0, "x"); h = h * 31 - 4; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { vals.Remove("x"); h = h * 31 - 5; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { vals.RemoveAt(0); h = h * 31 - 6; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        map.Remove(20);
        map.RemoveAt(0);
        map.TrimExcess();
        h = h * 31 + map.Count + map.Capacity;
        return h;
    }

    public static int IntStringGc(int x) {
        int h = 41;
        var map = new SortedList<int, string>(4);
        WeakReference w1 = PutIntString(map, 10, 'p', '1', x);
        WeakReference w2 = PutIntString(map, 20, 'p', '2', x);
        WeakReference w3 = PutIntString(map, 30, 'p', '3', x);
        GC.Collect();
        h = h * 31 + (w1.IsAlive ? 1 : 0) + (w2.IsAlive ? 2 : 0) + (w3.IsAlive ? 4 : 0);
        WeakReference w1b = OverwriteIntString(map, 0, 'q', '1', x);
        GC.Collect();
        h = h * 31 + (w1.IsAlive ? 1 : 0) + (w1b.IsAlive ? 2 : 0) + (w2.IsAlive ? 4 : 0) + (w3.IsAlive ? 8 : 0);
        map.Remove(20);
        GC.Collect();
        h = h * 31 + (w2.IsAlive ? 1 : 0) + (w1b.IsAlive ? 2 : 0) + (w3.IsAlive ? 4 : 0);
        map.RemoveAt(0);
        GC.Collect();
        h = h * 31 + (w1b.IsAlive ? 1 : 0) + (w3.IsAlive ? 2 : 0);
        map.Clear();
        GC.Collect();
        h = h * 31 + (w3.IsAlive ? 1 : 0) + map.Count;
        return h;
    }

    public static int StringIntBasicAndViews(int x) {
        int h = 43;
        var map = new SortedList<string, int>();
        map.Add(MakeFresh('d', 'k', x), x + 4);
        map.Add(MakeFresh('a', 'k', x), x + 1);
        map.Add(MakeFresh('c', 'k', x), x + 3);
        map.Add(MakeFresh('b', 'k', x), x + 2);
        map.Add(MakeFresh('e', 'k', x), x + 5);
        h = h * 31 + map.Count + map.Capacity;
        string pB = MakeFresh('b', 'k', x);
        string pZ = MakeFresh('z', 'k', x);
        h = h * 31 + (map.ContainsKey(pB) ? 1 : 0) + (map.ContainsKey(pZ) ? 2 : 0);
        h = h * 31 + map.IndexOfKey(pB) + map.IndexOfKey(pZ) * 3;
        h = h * 31 + map[pB];
        map[pB] = x + 22;
        map[pZ] = x + 99;
        h = h * 31 + map[pB] + map[pZ];
        int got = -555;
        bool ok = map.TryGetValue(MakeFresh('c', 'k', x), out got);
        h = h * 31 + (ok ? 1 : 0) + got;
        bool miss = map.TryGetValue(MakeFresh('y', 'k', x), out got);
        h = h * 31 + (miss ? 1 : 0) + got;
        h = h * 31 + (map.GetKeyAtIndex(0) == MakeFresh('a', 'k', x) ? 1 : 0);
        h = h * 31 + map.GetValueAtIndex(0);
        IList<string> keys = map.Keys;
        IList<int> vals = map.Values;
        h = h * 31 + keys.Count + vals.Count;
        h = h * 31 + (keys.IsReadOnly ? 1 : 0) + (vals.IsReadOnly ? 2 : 0);
        h = h * 31 + (keys.Contains(pB) ? 1 : 0) + keys.IndexOf(pB);
        h = h * 31 + (vals.Contains(x + 22) ? 1 : 0) + vals.IndexOf(x + 22);
        string[] kdst = new string[8];
        int[] vdst = new int[8];
        keys.CopyTo(kdst, 1);
        vals.CopyTo(vdst, 1);
        h = h * 31 + (kdst[2] == pB ? 3 : 0) + vdst[2];
        try { map.Add(null, 1); h = h * 31 - 1; } catch (ArgumentNullException e) { h = h * 31 + (e.ParamName == "key" ? 5 : 0) + e.Message.Length; }
        try { int _ = map[null]; h = h * 31 - 2; } catch (ArgumentNullException e) { h = h * 31 + (e.ParamName == "key" ? 5 : 0) + e.Message.Length; }
        try { map[null] = 1; h = h * 31 - 3; } catch (ArgumentNullException e) { h = h * 31 + (e.ParamName == "key" ? 5 : 0) + e.Message.Length; }
        try { map.Add(pB, 1); h = h * 31 - 4; } catch (ArgumentException e) { h = h * 31 + (e.ParamName == "key" ? 7 : 0) + e.Message.Length; }
        try { int _ = map[MakeFresh('w', 'k', x)]; h = h * 31 - 5; } catch (KeyNotFoundException e) { h = h * 31 + e.Message.Length; }
        try { keys.Add("q"); h = h * 31 - 6; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { keys[0] = "q"; h = h * 31 - 7; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        try { vals.Add(1); h = h * 31 - 8; } catch (NotSupportedException e) { h = h * 31 + e.Message.Length; }
        return h;
    }

    public static int StringIntGc(int x) {
        int h = 47;
        var map = new SortedList<string, int>(4);
        WeakReference w1 = PutStringInt(map, 'a', 'g', x, 1);
        WeakReference w2 = PutStringInt(map, 'b', 'g', x, 2);
        WeakReference w3 = PutStringInt(map, 'c', 'g', x, 3);
        GC.Collect();
        h = h * 31 + (w1.IsAlive ? 1 : 0) + (w2.IsAlive ? 2 : 0) + (w3.IsAlive ? 4 : 0);
        map.Remove(MakeFresh('b', 'g', x));
        GC.Collect();
        h = h * 31 + (w2.IsAlive ? 1 : 0) + (w1.IsAlive ? 2 : 0) + (w3.IsAlive ? 4 : 0);
        map.RemoveAt(0);
        GC.Collect();
        h = h * 31 + (w1.IsAlive ? 1 : 0) + (w3.IsAlive ? 2 : 0);
        map.Clear();
        GC.Collect();
        h = h * 31 + (w3.IsAlive ? 1 : 0) + map.Count;
        return h;
    }

    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] runs = [
            IntIntBasicAndShift, IntIntViews, IntIntExceptions,
            IntStringBasicAndViews, IntStringGc,
            StringIntBasicAndViews, StringIntGc
        ];
        foreach (var run in runs)
            Console.WriteLine($"SortedListMigration\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
