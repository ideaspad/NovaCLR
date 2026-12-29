#nullable disable
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Runtime.CompilerServices;

public sealed class TrackingIntCollection : Collection<int>
{
    public int Inserts;
    public int Sets;
    public int Removes;
    public int Clears;
    public bool ThrowOnInsert;
    public bool CollectInHook;

    public TrackingIntCollection() : base() { }
    public TrackingIntCollection(IList<int> list) : base(list) { }

    protected override void InsertItem(int index, int item)
    {
        if (ThrowOnInsert) throw new InvalidOperationException("blocked-insert");
        if (CollectInHook) GC.Collect();
        Inserts++;
        base.InsertItem(index, unchecked(item * 2 + 1));
    }

    protected override void SetItem(int index, int item)
    {
        Sets++;
        base.SetItem(index, unchecked(item + 10));
    }

    protected override void RemoveItem(int index)
    {
        Removes++;
        base.RemoveItem(index);
    }

    protected override void ClearItems()
    {
        Clears++;
        base.ClearItems();
    }

    public int PeekRaw(int index) => Items[index];
    public int RawCount() => Items.Count;
}

public sealed class TrackingStringCollection : Collection<string>
{
    public int Inserts;
    public int Sets;
    public int Removes;
    public int Clears;
    public string LastTag;

    public TrackingStringCollection() : base() { }
    public TrackingStringCollection(IList<string> list) : base(list) { }

    protected override void InsertItem(int index, string item)
    {
        Inserts++;
        LastTag = item;
        GC.Collect();
        base.InsertItem(index, item == null ? null : "[" + item + "]");
    }

    protected override void SetItem(int index, string item)
    {
        Sets++;
        base.SetItem(index, item == null ? null : "<" + item + ">");
    }

    protected override void RemoveItem(int index)
    {
        Removes++;
        base.RemoveItem(index);
    }

    protected override void ClearItems()
    {
        Clears++;
        base.ClearItems();
    }

    public string PeekRaw(int index) => Items[index];
}

public sealed class GcBox
{
    public WeakReference W0;
    public WeakReference W1;
}

public static class Entry
{
    public static int ReadOnlyCollectionInt(int x)
    {
        var list = new List<int>();
        list.Add(x);
        list.Add(17);
        list.Add(-5);
        var ro = new ReadOnlyCollection<int>(list);
        if (ro.Count != 3 || ro[0] != x || ro[1] != 17 || ro[2] != -5) return -1;
        if (!ro.Contains(17) || ro.Contains(999)) return -2;
        if (ro.IndexOf(-5) != 2 || ro.IndexOf(999) != -1) return -3;

        // Live wrapper visibility when backing List<int> mutates
        list.Add(42);
        list[1] = 88;
        if (ro.Count != 4 || ro[1] != 88 || ro[3] != 42) return -4;

        // CopyTo & GetEnumerator (foreach)
        int[] copy = new int[6];
        ro.CopyTo(copy, 1);
        int sum = 0;
        foreach (int v in ro) sum = unchecked(sum * 31 + v);
        int copySum = 0;
        for (int i = 1; i <= 4; i++) copySum = unchecked(copySum * 31 + copy[i]);
        if (sum != copySum) return -5;

        // ReadOnlyCollection<int>.Empty singleton + enumerator
        var e1 = ReadOnlyCollection<int>.Empty;
        var e2 = ReadOnlyCollection<int>.Empty;
        if (!ReferenceEquals(e1, e2) || e1.Count != 0 || e1.Contains(0) || e1.IndexOf(0) != -1) return -6;
        foreach (int _ in e1) return -7;

        // Array-backed ReadOnlyCollection<int>
        int[] arr = new int[] { 10, 20, x };
        var roArr = new ReadOnlyCollection<int>(arr);
        arr[1] = 25;
        if (roArr.Count != 3 || roArr[1] != 25 || roArr[2] != x) return -8;

        // Interface mutations throw NotSupportedException; IsReadOnly == true
        IList<int> il = ro;
        ICollection<int> ic = ro;
        if (!ic.IsReadOnly || il[0] != x) return -9;
        int caught = 0;
        try { il[0] = 1; } catch (NotSupportedException ex) { if (!string.IsNullOrEmpty(ex.Message)) caught |= 1; }
        try { il.Insert(0, 1); } catch (NotSupportedException) { caught |= 2; }
        try { il.RemoveAt(0); } catch (NotSupportedException) { caught |= 4; }
        try { ic.Add(1); } catch (NotSupportedException) { caught |= 8; }
        try { ic.Remove(88); } catch (NotSupportedException) { caught |= 16; }
        try { ic.Clear(); } catch (NotSupportedException) { caught |= 32; }
        try { _ = new ReadOnlyCollection<int>(null); } catch (ArgumentNullException ex) { if (ex.ParamName == "list") caught |= 64; }
        try { _ = ro[-1]; } catch (ArgumentOutOfRangeException) { caught |= 128; }
        try { _ = ro[4]; } catch (ArgumentOutOfRangeException) { caught |= 256; }
        if (caught != 511) return -1000 - caught;

        return unchecked(sum ^ (roArr[1] * 13) ^ caught);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadOnlyCollectionStringInner(int x, GcBox box)
    {
        var list = new List<string>();
        string s0 = "alpha:" + (x & 31).ToString();
        string s1 = "beta:" + ((~x) & 63).ToString();
        box.W0 = new WeakReference(s0);
        box.W1 = new WeakReference(s1);
        list.Add(s0);
        list.Add(null);
        list.Add(s1);
        var ro = new ReadOnlyCollection<string>(list);
        s0 = null;
        s1 = null;
        list = null; // only ro keeps the backing List<string> and its strings alive!
        GC.Collect();
        if (!box.W0.IsAlive || !box.W1.IsAlive) return -1;
        if (ro.Count != 3 || ro[1] != null || !ro.Contains(null) || ro.IndexOf(null) != 1) return -2;
        string probe = "beta:" + ((~x) & 63).ToString();
        if (!ro.Contains(probe) || ro.IndexOf(probe) != 2) return -3;

        string[] copy = new string[5];
        ro.CopyTo(copy, 1);
        if (copy[1] != ro[0] || copy[2] != null || copy[3] != probe) return -4;

        int h = 0;
        foreach (string s in ro) h = unchecked(h * 37 + (s == null ? 7 : s.Length + s[0]));

        // Live visibility on backing List<string>
        var liveList = new List<string>();
        liveList.Add("k0");
        var liveRo = new ReadOnlyCollection<string>(liveList);
        liveList.Add("k1:" + (x & 7).ToString());
        liveList[0] = "k0b";
        if (liveRo.Count != 2 || liveRo[0] != "k0b" || liveRo[1].Length < 4) return -5;

        // Empty + IList<string> NotSupportedException
        var e1 = ReadOnlyCollection<string>.Empty;
        var e2 = ReadOnlyCollection<string>.Empty;
        if (!ReferenceEquals(e1, e2) || e1.Count != 0) return -6;
        foreach (string _ in e1) return -7;

        IList<string> il = ro;
        ICollection<string> ic = ro;
        int caught = 0;
        if (!ic.IsReadOnly) return -8;
        try { il[0] = "z"; } catch (NotSupportedException) { caught |= 1; }
        try { il.Insert(0, "z"); } catch (NotSupportedException) { caught |= 2; }
        try { il.RemoveAt(0); } catch (NotSupportedException) { caught |= 4; }
        try { ic.Add("z"); } catch (NotSupportedException) { caught |= 8; }
        try { ic.Remove(probe); } catch (NotSupportedException) { caught |= 16; }
        try { ic.Clear(); } catch (NotSupportedException) { caught |= 32; }
        try { _ = new ReadOnlyCollection<string>(null); } catch (ArgumentNullException ex) { if (ex.ParamName == "list") caught |= 64; }
        try { _ = ro[3]; } catch (ArgumentOutOfRangeException) { caught |= 128; }
        if (caught != 255) return -1000 - caught;

        return unchecked(h ^ liveRo[0].Length ^ (liveRo[1].Length * 19) ^ caught);
    }

    public static int ReadOnlyCollectionStringAndGc(int x)
    {
        var box = new GcBox();
        int res = ReadOnlyCollectionStringInner(x, box);
        if (res < 0) return res;
        GC.Collect();
        if (box.W0.IsAlive || box.W1.IsAlive) return -9;
        return res;
    }

    public static int CollectionAndSubclassHooks(int x)
    {
        // Plain Collection<int> default ctor & live backing List<int> ctor
        var backing = new List<int>();
        backing.Add(10);
        var wrapped = new Collection<int>(backing);
        wrapped.Add(20);
        wrapped.Insert(1, x);
        wrapped[0] = 99;
        if (backing.Count != 3 || backing[0] != 99 || backing[1] != x || backing[2] != 20) return -1;
        backing.Add(77);
        if (wrapped.Count != 4 || wrapped[3] != 77 || !wrapped.Contains(77) || wrapped.IndexOf(77) != 3) return -2;
        if (!wrapped.Remove(x) || wrapped.Remove(123456)) return -3;
        wrapped.RemoveAt(0);
        if (wrapped.Count != 2 || wrapped[0] != 20 || wrapped[1] != 77) return -4;

        // Wrapping a read-only IList<int> inside Collection<int> throws NotSupportedException via CoreLib IL
        var roBacked = new Collection<int>(new ReadOnlyCollection<int>(backing));
        int roCaught = 0;
        try { roBacked.Add(1); } catch (NotSupportedException) { roCaught |= 1; }
        try { roBacked[0] = 2; } catch (NotSupportedException) { roCaught |= 2; }
        try { roBacked.Insert(0, 3); } catch (NotSupportedException) { roCaught |= 4; }
        try { roBacked.Remove(20); } catch (NotSupportedException) { roCaught |= 8; }
        try { roBacked.RemoveAt(0); } catch (NotSupportedException) { roCaught |= 16; }
        try { roBacked.Clear(); } catch (NotSupportedException) { roCaught |= 32; }
        try { _ = new Collection<int>(null); } catch (ArgumentNullException ex) { if (ex.ParamName == "list") roCaught |= 64; }
        if (roCaught != 127) return -1000 - roCaught;

        // Subclass TrackingIntCollection overriding InsertItem/SetItem/RemoveItem/ClearItems
        var track = new TrackingIntCollection();
        track.CollectInHook = true;
        track.Add(5);       // InsertItem -> 11
        track.Insert(0, 3); // InsertItem -> 7
        track[1] = 20;      // SetItem -> 30
        if (track.Inserts != 2 || track.Sets != 1 || track.Count != 2) return -10;
        if (track.PeekRaw(0) != 7 || track.PeekRaw(1) != 30 || track.RawCount() != 2) return -11;
        // Out-of-range checks in Collection<T> happen BEFORE virtual hook!
        int err = 0;
        try { track[2] = 9; } catch (ArgumentOutOfRangeException) { err |= 1; }
        try { track.Insert(3, 9); } catch (ArgumentOutOfRangeException) { err |= 2; }
        try { track.RemoveAt(-1); } catch (ArgumentOutOfRangeException) { err |= 4; }
        if (err != 7 || track.Inserts != 2 || track.Sets != 1 || track.Removes != 0) return -12;

        // Exception inside virtual hook unwinds cleanly without mutating list
        track.ThrowOnInsert = true;
        try { track.Add(99); return -13; } catch (InvalidOperationException ex) { if (ex.Message != "blocked-insert") return -14; }
        track.ThrowOnInsert = false;
        if (track.Count != 2) return -15;

        // Remove, RemoveAt, Clear hooks
        if (!track.Remove(30) || track.Removes != 1 || track.Count != 1) return -16;
        track.Clear();
        if (track.Clears != 1 || track.Count != 0) return -17;

        // Subclass TrackingStringCollection + GC rooting
        var strBacking = new List<string>();
        var strTrack = new TrackingStringCollection(strBacking);
        string raw = "item:" + (x & 15).ToString();
        strTrack.Add(raw); // InsertItem wraps into "[item:...]" and calls GC.Collect()
        raw = null;
        GC.Collect();
        if (strTrack.Inserts != 1 || strBacking.Count != 1 || strTrack.PeekRaw(0)[0] != '[') return -20;
        strTrack[0] = "upd";
        if (strTrack.Sets != 1 || strBacking[0] != "<upd>") return -21;
        strTrack.RemoveAt(0);
        if (strTrack.Removes != 1 || strTrack.Count != 0) return -22;

        int sum = 0;
        foreach (int v in wrapped) sum = unchecked(sum * 17 + v);
        return unchecked(sum ^ (track.Inserts * 100 + track.Sets * 10 + track.Removes * 3 + track.Clears) ^ strTrack.LastTag.Length);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static ReadOnlyDictionary<int, string> BuildLiveReadOnlyDict(int x, GcBox box)
    {
        var dict = new Dictionary<int, string>();
        string v1 = "one:" + (x & 31).ToString();
        string v2 = "two:" + ((~x) & 31).ToString();
        box.W0 = new WeakReference(v1);
        box.W1 = new WeakReference(v2);
        dict.Add(1, v1);
        dict[2] = v2;
        dict[3] = null;
        var ro = new ReadOnlyDictionary<int, string>(dict);
        string v4 = "four:" + ((x ^ 7) & 31).ToString();
        dict.Add(4, v4);
        dict.Remove(1);
        return ro;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadOnlyDictIntStringInner(int x, GcBox box)
    {
        var ro = BuildLiveReadOnlyDict(x, box);
        var keys = ro.Keys;
        var vals = ro.Values;
        if (!ReferenceEquals(keys, ro.Keys) || !ReferenceEquals(vals, ro.Values)) return -1;

        GC.Collect();
        if (box.W0.IsAlive) return -2; // removed from dict -> reclaimed
        if (!box.W1.IsAlive) return -3; // still retained by ro -> inner dict!

        if (ro.Count != 3 || keys.Count != 3 || vals.Count != 3) return -4;
        if (ro.ContainsKey(1) || !ro.ContainsKey(2) || !ro.ContainsKey(3) || !ro.ContainsKey(4)) return -5;
        if (!keys.Contains(4) || keys.Contains(1)) return -6;
        if (!ro.TryGetValue(2, out string got2) || got2 == null || got2[0] != 't') return -7;
        if (ro.TryGetValue(99, out string gotMissing) || gotMissing != null) return -8;
        if (ro[3] != null || ro[4][0] != 'f') return -9;

        // Enumeration of ReadOnlyDictionary, Keys, Values + CopyTo
        int keySum = 0;
        int valLenSum = 0;
        foreach (KeyValuePair<int, string> kv in ro)
        {
            keySum = unchecked(keySum + kv.Key);
            valLenSum = unchecked(valLenSum + (kv.Value == null ? 1 : kv.Value.Length));
        }
        int kSum2 = 0;
        foreach (int k in keys) kSum2 = unchecked(kSum2 + k);
        int vLen2 = 0;
        foreach (string s in vals) vLen2 = unchecked(vLen2 + (s == null ? 1 : s.Length));
        if (keySum != kSum2 || valLenSum != vLen2) return -10;

        int[] kCopy = new int[5];
        string[] vCopy = new string[5];
        keys.CopyTo(kCopy, 1);
        vals.CopyTo(vCopy, 1);
        if (kCopy[1] + kCopy[2] + kCopy[3] != keySum) return -11;

        // Empty singleton
        var e1 = ReadOnlyDictionary<int, string>.Empty;
        var e2 = ReadOnlyDictionary<int, string>.Empty;
        if (!ReferenceEquals(e1, e2) || e1.Count != 0 || e1.Keys.Count != 0 || e1.Values.Count != 0) return -12;
        if (e1.ContainsKey(1) || e1.TryGetValue(1, out _)) return -13;

        // Interface mutations throw NotSupportedException + KeyNotFound + ArgumentNull
        IDictionary<int, string> id = ro;
        ICollection<KeyValuePair<int, string>> ic = ro;
        ICollection<int> ik = keys;
        ICollection<string> iv = vals;
        if (!ic.IsReadOnly || !ik.IsReadOnly || !iv.IsReadOnly) return -14;
        if (!ic.Contains(new KeyValuePair<int, string>(2, got2))) return -15;
        int caught = 0;
        try { id.Add(9, "x"); } catch (NotSupportedException ex) { if (!string.IsNullOrEmpty(ex.Message)) caught |= 1; }
        try { id[2] = "x"; } catch (NotSupportedException) { caught |= 2; }
        try { id.Remove(2); } catch (NotSupportedException) { caught |= 4; }
        try { ic.Add(new KeyValuePair<int, string>(9, "x")); } catch (NotSupportedException) { caught |= 8; }
        try { ic.Remove(new KeyValuePair<int, string>(2, got2)); } catch (NotSupportedException) { caught |= 16; }
        try { ic.Clear(); } catch (NotSupportedException) { caught |= 32; }
        try { ik.Add(9); } catch (NotSupportedException) { caught |= 64; }
        try { ik.Clear(); } catch (NotSupportedException) { caught |= 128; }
        try { ik.Remove(2); } catch (NotSupportedException) { caught |= 256; }
        try { iv.Add("x"); } catch (NotSupportedException) { caught |= 512; }
        try { iv.Clear(); } catch (NotSupportedException) { caught |= 1024; }
        try { iv.Remove(got2); } catch (NotSupportedException) { caught |= 2048; }
        try { _ = ro[999]; } catch (KeyNotFoundException) { caught |= 4096; }
        try { _ = new ReadOnlyDictionary<int, string>(null); } catch (ArgumentNullException ex) { if (ex.ParamName == "dictionary") caught |= 8192; }
        if (caught != 16383) return -20000 - caught;

        return unchecked((keySum * 97 + valLenSum * 13) ^ caught);
    }

    public static int ReadOnlyDictionaryIntStringAndGc(int x)
    {
        var box = new GcBox();
        int res = ReadOnlyDictIntStringInner(x, box);
        if (res < 0) return res;
        GC.Collect();
        if (box.W1.IsAlive) return -17;
        return res;
    }

    public static int ReadOnlyDictionaryIntInt(int x)
    {
        var dict = new Dictionary<int, int> { [1] = x, [5] = 100 };
        var ro = new ReadOnlyDictionary<int, int>(dict);
        var keys = ro.Keys;
        var vals = ro.Values;
        dict[9] = unchecked(x + 7);
        dict.Remove(1);
        int sum = ro.Count + keys.Count + vals.Count + ro[5] + ro[9];
        if (ro.ContainsKey(1) || !ro.TryGetValue(9, out int v9) || v9 != unchecked(x + 7)) return -1;
        var empty = ReadOnlyDictionary<int, int>.Empty;
        if (!ReferenceEquals(empty, ReadOnlyDictionary<int, int>.Empty) || empty.Count != 0) return -2;
        IDictionary<int, int> id = ro;
        int caught = 0;
        try { id.Add(3, 4); } catch (NotSupportedException) { caught |= 1; }
        try { id[5] = 0; } catch (NotSupportedException) { caught |= 2; }
        try { id.Remove(5); } catch (NotSupportedException) { caught |= 4; }
        try { _ = ro[1]; } catch (KeyNotFoundException) { caught |= 8; }
        try { _ = new ReadOnlyDictionary<int, int>(null); } catch (ArgumentNullException ex) { if (ex.ParamName == "dictionary") caught |= 16; }
        if (caught != 31) return -100 - caught;
        foreach (var kv in ro) sum = unchecked(sum * 3 + kv.Key + kv.Value);
        return unchecked(sum ^ caught);
    }

    public static int LiveDictionaryView(int x)
    {
        var dict = new Dictionary<int, int>();
        var view = new ReadOnlyDictionary<int, int>(dict);
        dict[x] = unchecked(x + 3);
        int slot = x;
        if (!view.TryGetValue(slot, out slot) || slot != unchecked(x + 3)) return -11;
        if (!view.ContainsKey(x) || view[x] != slot) return -12;
        dict.Remove(x);
        if (view.TryGetValue(x, out slot) || slot != 0 || view.ContainsKey(x)) return -13;
        dict[x] = unchecked(5 - x);
        try { _ = view[~x]; }
        catch (KeyNotFoundException) { return unchecked(view[x] ^ 0x1A23); }
        return -14;
    }

    public static int Control(int x) => unchecked(x * 7 ^ 0x12345);

    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14")
            throw new InvalidOperationException();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] cases =
        [
            ReadOnlyCollectionInt,
            ReadOnlyCollectionStringAndGc,
            CollectionAndSubclassHooks,
            ReadOnlyDictionaryIntStringAndGc,
            ReadOnlyDictionaryIntInt,
            LiveDictionaryView,
            Control,
        ];
        foreach (var fn in cases)
            Console.WriteLine($"Entry\t{fn.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, fn)));
    }
}
