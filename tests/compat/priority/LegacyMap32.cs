using System;
using System.Collections;
using System.Collections.Specialized;

public static class LegacyMap32Cases
{
    public static int HashBasic(int x)
    {
        var a = new Hashtable();
        a.Add("item", x);
        a.Add("next", 5);
        int n = a.Count + (a.Contains("next") ? 2 : 0);
        a["item"] = x + 1;
        n += (int)a["item"]!;
        try { a.Add("item", 7); } catch (ArgumentException) { n += 4; }
        try { a.Add(null!, 3); } catch (ArgumentNullException) { n += 8; }
        a.Remove("next");
        a.Remove("missing");
        n += a["next"] == null ? 16 : 0;
        a.Clear();
        return n + a.Count + (a.IsReadOnly ? 32 : 0)
            + (a.IsFixedSize ? 64 : 0) + (a.IsSynchronized ? 128 : 0)
            + (a.SyncRoot == a.SyncRoot ? 256 : 0);
    }

    public static int HashViews(int x)
    {
        var a = new Hashtable();
        a.Add(5, x);
        ICollection keys = a.Keys;
        ICollection values = a.Values;
        a.Add(2, 1);
        GC.Collect();
        int n = keys.Count * 3 + values.Count;
        foreach (object key in keys) n += (int)key;
        foreach (object value in values) n += (int)value;
        a.Remove(2);
        return n + keys.Count + values.Count;
    }

    public static int HashCursor(int x)
    {
        var a = new Hashtable();
        a.Add(6, x);
        a.Add(2, 7);
        var e = a.GetEnumerator();
        int n = 0;
        try { n += (int)e.Key; } catch (InvalidOperationException) { n += 1; }
        while (e.MoveNext()) n += (int)e.Key + (int)e.Value!;
        e.Reset();
        while (e.MoveNext())
        {
            DictionaryEntry item = e.Entry;
            n += (int)item.Key + (int)item.Value!;
        }
        var f = a.GetEnumerator();
        a.Add(3, 4);
        try { f.MoveNext(); } catch (InvalidOperationException) { n += 8; }
        return n;
    }

    public static int HashCopy(int x)
    {
        var a = new Hashtable();
        a.Add(7, x);
        a.Add(2, 3);
        object[] items = new object[3];
        a.CopyTo(items, 1);
        a.Clear();
        GC.Collect();
        var u = (DictionaryEntry)items[1];
        var v = (DictionaryEntry)items[2];
        return (int)u.Key * 10 + (int)u.Value! + (int)v.Key + (int)v.Value!;
    }

    public static int SortedBasic(int x)
    {
        var a = new SortedList();
        a.Add("item", x);
        a.Add("next", 5);
        int n = a.Count + (a.Contains("next") ? 2 : 0);
        a["item"] = x + 1;
        n += (int)a["item"]!;
        try { a.Add("item", 7); } catch (ArgumentException) { n += 4; }
        try { a.Add(null!, 3); } catch (ArgumentNullException) { n += 8; }
        a.Remove("next");
        a.Remove("missing");
        n += a["next"] == null ? 16 : 0;
        a.Clear();
        return n + a.Count + (a.IsReadOnly ? 32 : 0)
            + (a.IsFixedSize ? 64 : 0) + (a.IsSynchronized ? 128 : 0)
            + (a.SyncRoot == a.SyncRoot ? 256 : 0);
    }

    public static int SortedViews(int x)
    {
        var a = new SortedList();
        a.Add(5, x);
        ICollection keys = a.Keys;
        ICollection values = a.Values;
        a.Add(2, 1);
        GC.Collect();
        int n = keys.Count * 3 + values.Count;
        foreach (object key in keys) n += (int)key;
        foreach (object value in values) n += (int)value;
        a.Remove(2);
        return n + keys.Count + values.Count;
    }

    public static int SortedCursor(int x)
    {
        var a = new SortedList();
        a.Add(6, x);
        a.Add(2, 7);
        var e = a.GetEnumerator();
        int n = 0;
        try { n += (int)e.Key; } catch (InvalidOperationException) { n += 1; }
        while (e.MoveNext()) n += (int)e.Key + (int)e.Value!;
        e.Reset();
        while (e.MoveNext())
        {
            DictionaryEntry item = e.Entry;
            n += (int)item.Key + (int)item.Value!;
        }
        var f = a.GetEnumerator();
        a.Add(3, 4);
        try { f.MoveNext(); } catch (InvalidOperationException) { n += 8; }
        return n;
    }

    public static int SortedCopy(int x)
    {
        var a = new SortedList();
        a.Add(7, x);
        a.Add(2, 3);
        object[] items = new object[3];
        a.CopyTo(items, 1);
        a.Clear();
        GC.Collect();
        var u = (DictionaryEntry)items[1];
        var v = (DictionaryEntry)items[2];
        return (int)u.Key * 10 + (int)u.Value! + (int)v.Key + (int)v.Value!;
    }

    public static int HybridBasic(int x)
    {
        var a = new HybridDictionary();
        a.Add("item", x);
        a.Add("next", 5);
        int n = a.Count + (a.Contains("next") ? 2 : 0);
        a["item"] = x + 1;
        n += (int)a["item"]!;
        try { a.Add("item", 7); } catch (ArgumentException) { n += 4; }
        try { a.Add(null!, 3); } catch (ArgumentNullException) { n += 8; }
        a.Remove("next");
        a.Remove("missing");
        n += a["next"] == null ? 16 : 0;
        a.Clear();
        return n + a.Count + (a.IsReadOnly ? 32 : 0)
            + (a.IsFixedSize ? 64 : 0) + (a.IsSynchronized ? 128 : 0)
            + (a.SyncRoot == a.SyncRoot ? 256 : 0);
    }

    public static int HybridViews(int x)
    {
        var a = new HybridDictionary();
        a.Add(5, x);
        ICollection keys = a.Keys;
        ICollection values = a.Values;
        a.Add(2, 1);
        GC.Collect();
        int n = keys.Count * 3 + values.Count;
        foreach (object key in keys) n += (int)key;
        foreach (object value in values) n += (int)value;
        a.Remove(2);
        return n + keys.Count + values.Count;
    }

    public static int HybridCursor(int x)
    {
        var a = new HybridDictionary();
        a.Add(6, x);
        a.Add(2, 7);
        var e = a.GetEnumerator();
        int n = 0;
        try { n += (int)e.Key; } catch (InvalidOperationException) { n += 1; }
        while (e.MoveNext()) n += (int)e.Key + (int)e.Value!;
        e.Reset();
        while (e.MoveNext())
        {
            DictionaryEntry item = e.Entry;
            n += (int)item.Key + (int)item.Value!;
        }
        var f = a.GetEnumerator();
        a.Add(3, 4);
        try { f.MoveNext(); } catch (InvalidOperationException) { n += 8; }
        return n;
    }

    public static int HybridCopy(int x)
    {
        var a = new HybridDictionary();
        a.Add(7, x);
        a.Add(2, 3);
        object[] items = new object[3];
        a.CopyTo(items, 1);
        a.Clear();
        GC.Collect();
        var u = (DictionaryEntry)items[1];
        var v = (DictionaryEntry)items[2];
        return (int)u.Key * 10 + (int)u.Value! + (int)v.Key + (int)v.Value!;
    }

    public static int ListBasic(int x)
    {
        var a = new ListDictionary();
        a.Add("item", x);
        a.Add("next", 5);
        int n = a.Count + (a.Contains("next") ? 2 : 0);
        a["item"] = x + 1;
        n += (int)a["item"]!;
        try { a.Add("item", 7); } catch (ArgumentException) { n += 4; }
        try { a.Add(null!, 3); } catch (ArgumentNullException) { n += 8; }
        a.Remove("next");
        a.Remove("missing");
        n += a["next"] == null ? 16 : 0;
        a.Clear();
        return n + a.Count + (a.IsReadOnly ? 32 : 0)
            + (a.IsFixedSize ? 64 : 0) + (a.IsSynchronized ? 128 : 0)
            + (a.SyncRoot == a.SyncRoot ? 256 : 0);
    }

    public static int ListViews(int x)
    {
        var a = new ListDictionary();
        a.Add(5, x);
        ICollection keys = a.Keys;
        ICollection values = a.Values;
        a.Add(2, 1);
        GC.Collect();
        int n = keys.Count * 3 + values.Count;
        foreach (object key in keys) n += (int)key;
        foreach (object value in values) n += (int)value;
        a.Remove(2);
        return n + keys.Count + values.Count;
    }

    public static int ListCursor(int x)
    {
        var a = new ListDictionary();
        a.Add(6, x);
        a.Add(2, 7);
        var e = a.GetEnumerator();
        int n = 0;
        try { n += (int)e.Key; } catch (InvalidOperationException) { n += 1; }
        while (e.MoveNext()) n += (int)e.Key + (int)e.Value!;
        e.Reset();
        while (e.MoveNext())
        {
            DictionaryEntry item = e.Entry;
            n += (int)item.Key + (int)item.Value!;
        }
        var f = a.GetEnumerator();
        a.Add(3, 4);
        try { f.MoveNext(); } catch (InvalidOperationException) { n += 8; }
        return n;
    }

    public static int ListCopy(int x)
    {
        var a = new ListDictionary();
        a.Add(7, x);
        a.Add(2, 3);
        object[] items = new object[3];
        a.CopyTo(items, 1);
        a.Clear();
        GC.Collect();
        var u = (DictionaryEntry)items[1];
        var v = (DictionaryEntry)items[2];
        return (int)u.Key * 10 + (int)u.Value! + (int)v.Key + (int)v.Value!;
    }

    public static int OrderedBasic(int x)
    {
        var a = new OrderedDictionary();
        a.Add("item", x);
        a.Add("next", 5);
        int n = a.Count + (a.Contains("next") ? 2 : 0);
        a["item"] = x + 1;
        n += (int)a["item"]!;
        try { a.Add("item", 7); } catch (ArgumentException) { n += 4; }
        try { a.Add(null!, 3); } catch (ArgumentNullException) { n += 8; }
        a.Remove("next");
        a.Remove("missing");
        n += a["next"] == null ? 16 : 0;
        a.Clear();
        return n + a.Count + (a.IsReadOnly ? 32 : 0);
    }

    public static int OrderedViews(int x)
    {
        var a = new OrderedDictionary();
        a.Add(5, x);
        ICollection keys = a.Keys;
        ICollection values = a.Values;
        a.Add(2, 1);
        GC.Collect();
        int n = keys.Count * 3 + values.Count;
        foreach (object key in keys) n += (int)key;
        foreach (object value in values) n += (int)value;
        a.Remove(2);
        return n + keys.Count + values.Count;
    }

    public static int OrderedCursor(int x)
    {
        var a = new OrderedDictionary();
        a.Add(6, x);
        a.Add(2, 7);
        var e = a.GetEnumerator();
        int n = 0;
        try { n += (int)e.Key; } catch (InvalidOperationException) { n += 1; }
        while (e.MoveNext()) n += (int)e.Key + (int)e.Value!;
        e.Reset();
        while (e.MoveNext())
        {
            DictionaryEntry item = e.Entry;
            n += (int)item.Key + (int)item.Value!;
        }
        var f = a.GetEnumerator();
        a.Add(3, 4);
        try { f.MoveNext(); } catch (InvalidOperationException) { n += 8; }
        return n;
    }

    public static int OrderedCopy(int x)
    {
        var a = new OrderedDictionary();
        a.Add(7, x);
        a.Add(2, 3);
        object[] items = new object[3];
        a.CopyTo(items, 1);
        a.Clear();
        GC.Collect();
        var u = (DictionaryEntry)items[1];
        var v = (DictionaryEntry)items[2];
        return (int)u.Key * 10 + (int)u.Value! + (int)v.Key + (int)v.Value!;
    }

    public static int SortedAccess(int x)
    {
        var a = new SortedList(6) { [5] = x, [1] = 1 };
        int n = a.Capacity + (int)a.GetByIndex(0)! + (int)a.GetKey(1);
        a.SetByIndex(0, 9);
        if (a.ContainsKey(5)) n += 2;
        if (a.ContainsValue(9)) n += 4;
        n += a.IndexOfKey(1) + a.IndexOfValue(9);
        IList keys = a.GetKeyList();
        IList values = a.GetValueList();
        a.Add(3, 7);
        n += (int)keys[1]! + (int)values[1]!;
        a.RemoveAt(0);
        a.Capacity = 12;
        a.TrimToSize();
        return n + a.Capacity + keys.Count + values.Count;
    }

    public static int HashConstruct(int x)
    {
        var t = new Hashtable(11, 0.6f) { [7] = x };
        var a = new Hashtable(t, 0.7f);
        var b = new Hashtable(t);
        var c = new Hashtable(3);
        c.Add(9, 17);
        return (int)a[7]! + (int)b[7]! + (c.ContainsKey(9) ? 2 : 0) + (c.ContainsValue(17) ? 4 : 0);
    }

    public static int SortedConstruct(int x)
    {
        var t = new Hashtable(1) { [3] = x, [1] = 8 };
        var a = new SortedList(t);
        var b = new SortedList((IComparer?)null);
        var c = new SortedList((IComparer?)null, 3);
        var d = new SortedList(t, null);
        return (int)a[3]! + b.Count + c.Capacity + (int)d.GetByIndex(0)!;
    }

    public static int HybridConstruct(int x)
    {
        var a = new HybridDictionary(true) { ["First"] = x };
        var b = new HybridDictionary(15) { ["first"] = 1 };
        var c = new HybridDictionary(3, true) { ["last"] = 2 };
        var d = new ListDictionary(null) { [1] = 7 };
        return (int)a["FIRST"]! + (b.Contains("FIRST") ? 8 : 0) + (int)c["Last"]! + (int)d[1]!;
    }

    public static int OrderedAccess(int x)
    {
        var a = new OrderedDictionary(6);
        a.Add("first", x);
        a.Add("last", 4);
        a.Insert(1, "middle", 9);
        a[0] = x + 1;
        var b = a.AsReadOnly();
        int n = (int)b[0]! + (int)b[1]! + (b.IsReadOnly ? 1 : 0);
        try { b.Add("more", 7); } catch (NotSupportedException) { n += 2; }
        a.RemoveAt(1);
        return n + b.Count + (int)b[1]!;
    }

    public static int HashComparers(int x)
    {
        var t = new Hashtable { [1] = x };
        var a = new Hashtable((IEqualityComparer?)null);
        var b = new Hashtable(5, (IEqualityComparer?)null);
        var c = new Hashtable(t, (IEqualityComparer?)null);
        var d = new Hashtable(3, 0.9f, null);
        var e = new Hashtable(t, 0.7f, null);
        var f = new OrderedDictionary(null);
        var g = new OrderedDictionary(3, null);
        return a.Count + b.Count + (int)c[1]! + d.Count + (int)e[1]! + f.Count + g.Count;
    }

    public static int HashWrap(int x)
    {
        var a = new Hashtable { [7] = x };
        var b = (Hashtable)a.Clone();
        var c = Hashtable.Synchronized(a);
        c[7] = x + 1;
        return (int)b[7]! + (int)a[7]! + (c.IsSynchronized ? 2 : 0) + (a.SyncRoot == c.SyncRoot ? 4 : 0);
    }

    public static int SortedWrap(int x)
    {
        var a = new SortedList { [7] = x };
        var b = (SortedList)a.Clone();
        var c = SortedList.Synchronized(a);
        c[7] = x + 1;
        return (int)b[7]! + (int)a[7]! + (c.IsSynchronized ? 2 : 0) + (a.SyncRoot == c.SyncRoot ? 4 : 0);
    }

    public static int Interface(int x)
    {
        IDictionary a = new Hashtable();
        a.Add(3, x);
        a[4] = 9;
        int n = (int)a[3]! + a.Count + (a.IsFixedSize ? 1 : 0) + (a.IsReadOnly ? 2 : 0);
        var e = a.GetEnumerator();
        while (e.MoveNext()) n += (int)e.Key;
        if (a.Contains(4)) n += a.Values.Count + a.Keys.Count;
        a.Remove(3);
        a.Clear();
        return n + a.Count;
    }

    public static int Entry(int x)
    {
        var a = new DictionaryEntry(4, x);
        var b = a;
        a.Key = 7;
        a.Value = 9;
        object boxed = b;
        GC.Collect();
        var c = (DictionaryEntry)boxed;
        return (int)a.Key + (int)a.Value! + (int)b.Key + (int)c.Value!;
    }

    public static int Deconstruct(int x)
    {
        var a = new DictionaryEntry(3, x);
        a.Deconstruct(out object k, out object? v);
        a.Key = 5;
        return (int)k + (int)v! + (int)a.Key;
    }

    public static int LargeHybrid(int x)
    {
        var a = new HybridDictionary(true);
        a.Add("alpha", 8);
        a["bravo"] = 2;
        a["charlie"] = 3;
        a["delta"] = 4;
        a["echo"] = 5;
        a["fox"] = 6;
        a["golf"] = 7;
        a["hotel"] = 8;
        a["india"] = x;
        int n = (int)a["INDIA"]! + (int)a["ALPHA"]! + a.Count;
        a.Remove("BrAVo");
        try { a.Add("ECHO", 9); } catch (ArgumentException) { n += 16; }
        return n + a.Count;
    }

    public static int ForEach(int x)
    {
        var a = new Hashtable { [1] = x, [2] = 5, [3] = null };
        int n = 0;
        foreach (DictionaryEntry item in a)
            n += (int)item.Key + (item.Value == null ? 9 : (int)item.Value);
        return n;
    }

    public static int Rejection(int x)
    {
        int n = 0;
        try { n += new Hashtable(-1).Count; } catch (ArgumentOutOfRangeException) { n += 1; }
        try { n += new Hashtable(3, 1.2f).Count; } catch (ArgumentOutOfRangeException) { n += 2; }
        try { n += new Hashtable((IDictionary)null!).Count; } catch (ArgumentNullException) { n += 4; }
        try { n += new SortedList(-1).Count; } catch (ArgumentOutOfRangeException) { n += 8; }
        var a = new SortedList { [11] = x };
        try { a.RemoveAt(-1); } catch (ArgumentOutOfRangeException) { n += 16; }
        try { a.Capacity = 0; } catch (ArgumentOutOfRangeException) { n += 32; }
        try { a.GetValueList()[0] = 10; } catch (NotSupportedException) { n += 64; }
        try { a.CopyTo(new object[0], 0); } catch (ArgumentException) { n += 128; }
        return n + (int)a[11]!;
    }

    public static int HashOldComparers(int x)
    {
#pragma warning disable CS0618
        var t = new Hashtable { [9] = x };
        var a = new Hashtable((IHashCodeProvider?)null, null);
        var b = new Hashtable(4, (IHashCodeProvider?)null, null);
        var c = new Hashtable(t, (IHashCodeProvider?)null, null);
        var d = new Hashtable(4, 0.6f, null, null);
        var e = new Hashtable(t, 0.6f, null, null);
        return a.Count + b.Count + (int)c[9]! + d.Count + (int)e[9]!;
#pragma warning restore CS0618
    }

    public static int StringsMap(int x)
    {
        var t = new StringDictionary();
        t.Add("First", "Hello");
        t.Add("SECOND", null);
        int n = t["first"]!.Length + t.Count;
        t["FIRST"] = "world";
        if (t.ContainsKey("first")) n += 4;
        if (t.ContainsValue("world")) n += 8;
        if (t.ContainsValue(null)) n += 16;
        if (t.ContainsValue("WORLD")) n += 32;
        if (t.IsSynchronized) n += 64;
        if (t.SyncRoot == t.SyncRoot) n += 128;
        var keys = t.Keys;
        var values = t.Values;
        t.Remove("Second");
        n += keys.Count + values.Count;
        t.Clear();
        return n + x + keys.Count;
    }

    public static int StringsMapCursor(int x)
    {
        var t = new StringDictionary { ["Foo"] = "ab", ["BAR"] = "cde" };
        var e = t.GetEnumerator();
        int n = 0;
        while (e.MoveNext())
        {
            var entry = (DictionaryEntry)e.Current;
            n += ((string)entry.Key == "foo" ? 1 : 0) + ((string)entry.Value!).Length;
        }
        object[] entries = new object[3];
        t.CopyTo(entries, 1);
        t.Clear();
        var a = (DictionaryEntry)entries[1];
        var b = (DictionaryEntry)entries[2];
        return n + x + ((string)a.Value!).Length + ((string)b.Value!).Length;
    }

    public static int StringsList(int x)
    {
        var s = new StringCollection();
        int n = s.Add("ab");
        s.AddRange(new string?[] { "c", null, "de" });
        s.Insert(1, "item");
        s[0] = "foo";
        if (s.Contains(null)) n += 1;
        if (s.IsReadOnly) n += 2;
        if (s.IsSynchronized) n += 4;
        if (s.SyncRoot == s.SyncRoot) n += 8;
        n += s.Count + s[0]!.Length + s.IndexOf("de");
        var dest = new string?[7];
        s.CopyTo(dest, 2);
        s.Remove("item");
        s.RemoveAt(1);
        n += s.Count + dest[3]!.Length;
        s.Clear();
        return x + n + s.Count;
    }

    public static int StringsListCursor(int x)
    {
        var s = new StringCollection { "abc", null, "de" };
        int n = 0;
        StringEnumerator e = s.GetEnumerator();
        try { n += e.Current!.Length; } catch (InvalidOperationException) { n += 1; }
        while (e.MoveNext()) n += e.Current == null ? 8 : e.Current.Length;
        e.Reset();
        if (e.MoveNext()) n += e.Current!.Length;
        s[1] = "a";
        try { e.MoveNext(); } catch (InvalidOperationException) { n += 16; }
        foreach (string? word in s) n += word!.Length;
        return n + x;
    }

    public static int StringsErrors(int x)
    {
        var t = new StringDictionary { ["id"] = "value" };
        var s = new StringCollection { "item" };
        int n = 0;
        try { t.Add("Id", "abc"); } catch (ArgumentException) { n += 1; }
        try { t.Add(null!, "value"); } catch (ArgumentNullException) { n += 2; }
        try { s.Insert(-1, null); } catch (ArgumentOutOfRangeException) { n += 4; }
        try { s.AddRange(null!); } catch (ArgumentNullException) { n += 8; }
        try { s.CopyTo(new string[0], 0); } catch (ArgumentException) { n += 16; }
        return x + n + t.Count + s.Count;
    }

    public static int OrderedInterface(int x)
    {
        IOrderedDictionary a = new OrderedDictionary();
        a.Add("first", x);
        a.Insert(0, "before", 7);
        a[1] = x + 1;
        int n = (int)a[1]!;
        var e = a.GetEnumerator();
        while (e.MoveNext()) n += (int)e.Value!;
        a.RemoveAt(0);
        return n + a.Count + (int)a["first"]!;
    }

    public static int CaseInsensitiveMaps(int x)
    {
        var a = CollectionsUtil.CreateCaseInsensitiveHashtable();
        var b = CollectionsUtil.CreateCaseInsensitiveHashtable(5);
        var c = CollectionsUtil.CreateCaseInsensitiveSortedList();
        a["First"] = x;
        b["SeconD"] = 9;
        c["Bravo"] = 11;
        c["alpha"] = 5;
        var d = CollectionsUtil.CreateCaseInsensitiveHashtable(a);
        int n = (int)d["FIRST"]! + (int)b["second"]! + (int)c.GetByIndex(0)!;
        try { d.Add("first", 8); } catch (ArgumentException) { n += 4; }
        try { c.Add("BRAVO", 8); } catch (ArgumentException) { n += 8; }
        return n + (int)c["AlphA"]!;
    }

    public static int CaseInsensitiveCopy(int x)
    {
        var utility = new CollectionsUtil();
        var source = new Hashtable { ["A"] = 1, ["a"] = 2 };
        int n = utility == null ? 1 : 0;
        try { n += CollectionsUtil.CreateCaseInsensitiveHashtable(source).Count; }
        catch (ArgumentException) { n += 4; }
        var t = CollectionsUtil.CreateCaseInsensitiveHashtable();
        t["Alpha"] = x;
        var clone = (Hashtable)t.Clone();
        clone["ALPHA"] = 6;
        return n + clone.Count + (int)t["ALpha"]! + (int)clone["Alpha"]!;
    }

    public static int SharedViews(int x)
    {
        var a = new SortedList { [4] = x, [1] = 12 };
        IList keys = a.GetKeyList();
        ICollection values = a.Values;
        var e = keys.GetEnumerator();
        e.MoveNext();
        a.Add(2, 1);
        int n = keys.Count + values.Count;
        try { e.MoveNext(); } catch (InvalidOperationException) { n += 4; }
        int[] buffer = new int[4];
        values.CopyTo(buffer, 1);
        object[] copy = new object[3];
        keys.CopyTo(copy, 0);
        a.Clear();
        return n + buffer[1] + buffer[2] + buffer[3] + (int)copy[1]! + values.Count;
    }

    public static int DictionaryOverwrite(int x)
    {
        var a = new Hashtable { [1] = x, [2] = 8, [3] = 5 };
        IDictionary map = a;
        int n = map.Count;
        var e = a.GetEnumerator();
        e.MoveNext();
        a[1] = null;
        if (a.ContainsValue(null)) n += 4;
        try { e.MoveNext(); } catch (InvalidOperationException) { n += 8; }
        try { map.Remove(null!); } catch (ArgumentNullException) { n += 16; }
        map[1] = x;
        return n + (int)a[1]!;
    }
}
