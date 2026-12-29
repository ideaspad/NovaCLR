using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;

public static class Entry {
    private sealed class Holder {
        public LinkedList<int> IntList;
        public LinkedList<string> StrList;
        public LinkedListNode<string> StrNode;
    }

    private sealed class GcBox {
        public LinkedList<string> List;
        public LinkedListNode<string> Held;
        public WeakReference WList;
        public WeakReference WN1;
        public WeakReference WN2;
        public WeakReference WN3;
        public WeakReference WS1;
        public WeakReference WS2;
        public WeakReference WS3;
    }

    private static LinkedList<int> s_cached;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static string MakeDyn(char c, int len) {
        return new string(c, len);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static LinkedList<int> MakeIntList(int a, int b, int c) {
        var ll = new LinkedList<int>();
        ll.AddLast(a);
        ll.AddLast(b);
        ll.AddLast(c);
        return ll;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static GcBox BuildCyclicStrings(int x) {
        var box = new GcBox();
        var list = new LinkedList<string>();
        var s1 = MakeDyn((char)('a' + ((x & 7))), 5);
        var s2 = MakeDyn((char)('i' + ((x & 7))), 6);
        var s3 = MakeDyn((char)('q' + ((x & 7))), 7);
        var n1 = list.AddLast(s1);
        var n2 = list.AddLast(s2);
        var n3 = list.AddLast(s3);
        box.WList = new WeakReference(list);
        box.WN1 = new WeakReference(n1);
        box.WN2 = new WeakReference(n2);
        box.WN3 = new WeakReference(n3);
        box.WS1 = new WeakReference(s1);
        box.WS2 = new WeakReference(s2);
        box.WS3 = new WeakReference(s3);
        return box;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static GcBox BuildRemovableStrings() {
        var box = new GcBox();
        var list = new LinkedList<string>();
        var s1 = MakeDyn('x', 5);
        var s2 = MakeDyn('y', 6);
        var s3 = MakeDyn('z', 7);
        var n1 = list.AddLast(s1);
        var n2 = list.AddLast(s2);
        var n3 = list.AddLast(s3);
        box.List = list;
        box.WList = new WeakReference(list);
        box.WN1 = new WeakReference(n1);
        box.WN2 = new WeakReference(n2);
        box.WN3 = new WeakReference(n3);
        box.WS1 = new WeakReference(s1);
        box.WS2 = new WeakReference(s2);
        box.WS3 = new WeakReference(s3);
        return box;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool CheckThreeStrings(LinkedList<string> list) {
        return list.First.Value == "xxxxx" && list.First.Next.Value == "yyyyyy" && list.Last.Value == "zzzzzzz";
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool CheckTwoNodes(LinkedList<string> list) {
        return list.Count == 2 && list.First.Next == list.Last && list.Last.Previous == list.First;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool CheckDetachedNode(LinkedListNode<string> held) {
        return held.List == null && held.Next == null && held.Previous == null && held.Value == "mmmmmmmm";
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void RemoveMiddle(LinkedList<string> list) {
        var mid = list.First.Next;
        list.Remove(mid);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static GcBox BuildDetachedNode() {
        var box = new GcBox();
        var list = new LinkedList<string>();
        var s = MakeDyn('m', 8);
        var n = list.AddLast(s);
        box.WN1 = new WeakReference(n);
        box.WS1 = new WeakReference(s);
        list.RemoveFirst();
        box.Held = n;
        return box;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static LinkedList<string>.Enumerator BuildDroppedListEnumerator(GcBox box) {
        var list = new LinkedList<string>();
        var s1 = MakeDyn('d', 5);
        var s2 = MakeDyn('e', 6);
        list.AddLast(s1);
        list.AddLast(s2);
        box.WList = new WeakReference(list);
        box.WS1 = new WeakReference(s1);
        box.WS2 = new WeakReference(s2);
        return list.GetEnumerator();
    }

    public static int IntCoreOps(int x) {
        var list = new LinkedList<int>();
        if (list.Count != 0 || list.First != null || list.Last != null) return -1;
        if (list.Contains(x) || list.Find(x) != null || list.FindLast(x) != null || list.Remove(x)) return -2;

        // Single-node circular invariants
        var n1 = list.AddFirst(x);
        if (list.Count != 1 || list.First != n1 || list.Last != n1) return -3;
        if (n1.List != list || n1.Next != null || n1.Previous != null || n1.Value != x) return -4;

        // AddLast, AddBefore(head), AddAfter(tail), AddBefore(mid), AddAfter(mid)
        var n2 = list.AddLast(x ^ 1);
        var n0 = list.AddBefore(n1, ~x);
        var n3 = list.AddAfter(n2, 77);
        var nMid = new LinkedListNode<int>(42);
        if (nMid.List != null || nMid.Next != null || nMid.Previous != null || nMid.Value != 42) return -5;
        list.AddAfter(n1, nMid);
        var nPre = new LinkedListNode<int>(x);
        list.AddBefore(nMid, nPre);
        // Expected order: [n0(~x), n1(x), nPre(x), nMid(42), n2(x^1), n3(77)]
        if (list.Count != 6 || list.First != n0 || list.Last != n3) return -6;
        if (n0.Previous != null || n0.Next != n1 || n1.Previous != n0 || n1.Next != nPre) return -7;
        if (nPre.Previous != n1 || nPre.Next != nMid || nMid.Previous != nPre || nMid.Next != n2) return -8;
        if (n2.Previous != nMid || n2.Next != n3 || n3.Previous != n2 || n3.Next != null) return -9;
        if (nMid.List != list || nPre.List != list) return -10;

        // Find / FindLast with duplicates
        if (list.Find(x) != n1 || list.FindLast(x) != nPre || !list.Contains(42) || list.Contains(99999)) return -11;

        // Mutate node value
        nMid.Value = 43;
        if (list.Find(42) != null || list.Find(43) != nMid) return -12;

        // Remove(T) removes first match (n1)
        if (!list.Remove(x) || list.Count != 5 || n1.List != null || n1.Next != null || n1.Previous != null) return -13;
        if (list.Find(x) != nPre || list.FindLast(x) != nPre) return -14;

        // Re-attach previously removed n1 at head via AddFirst(node) and move n3 via RemoveLast + AddLast(node)
        list.AddFirst(n1);
        if (list.First != n1 || n1.List != list || n1.Next != n0 || n0.Previous != n1) return -15;
        list.RemoveLast();
        if (n3.List != null || n3.Next != null || n3.Previous != null || list.Last != n2) return -16;
        list.AddLast(n3);
        if (list.Last != n3 || n3.List != list || n3.Previous != n2 || n2.Next != n3) return -17;

        // RemoveFirst & Remove(node) down to single node and empty
        list.RemoveFirst(); // removes n1
        list.Remove(nMid);
        list.Remove(nPre);
        list.Remove(n2);
        list.Remove(n0);
        if (list.Count != 1 || list.First != n3 || list.Last != n3 || n3.Next != null || n3.Previous != null) return -18;
        list.RemoveFirst();
        if (list.Count != 0 || list.First != null || list.Last != null || n3.List != null) return -19;

        // Clear invalidates all nodes but keeps their Value
        var c1 = list.AddLast(11);
        var c2 = list.AddLast(22);
        var c3 = list.AddLast(33);
        list.Clear();
        if (list.Count != 0 || list.First != null || list.Last != null) return -20;
        if (c1.List != null || c1.Next != null || c1.Previous != null || c1.Value != 11) return -21;
        if (c2.List != null || c2.Next != null || c2.Previous != null || c2.Value != 22) return -22;
        if (c3.List != null || c3.Next != null || c3.Previous != null || c3.Value != 33) return -23;

        // AddLast(node) on empty list and AddFirst(node) on empty list
        list.AddLast(c2);
        if (list.Count != 1 || list.First != c2 || list.Last != c2 || c2.List != list) return -24;
        list.Clear();
        list.AddFirst(c1);
        if (list.Count != 1 || list.First != c1 || list.Last != c1 || c1.List != list) return -25;
        return 801;
    }

    public static int StringCoreOps(int x) {
        var list = new LinkedList<string>();
        var a1 = list.AddLast("aaa");
        var nNull1 = list.AddLast((string)null);
        var dyn = MakeDyn('a', 3); // distinct instance, equal to "aaa"
        var a2 = list.AddLast(dyn);
        var nNull2 = list.AddLast((string)null);
        var b = list.AddBefore(a1, "bbb");
        var c = list.AddAfter(nNull2, "ccc");

        // Order: ["bbb", "aaa", null, dyn("aaa"), null, "ccc"]
        if (list.Count != 6 || list.First != b || list.Last != c) return -1;
        if (!list.Contains(null) || !list.Contains("aaa") || !list.Contains(MakeDyn('a', 3)) || list.Contains("zzz")) return -2;
        if (list.Find(null) != nNull1 || list.FindLast(null) != nNull2) return -3;
        if (list.Find(MakeDyn('a', 3)) != a1 || list.FindLast("aaa") != a2) return -4;

        // Remove(null) removes first null
        if (!list.Remove((string)null) || nNull1.List != null || list.Find(null) != nNull2) return -5;
        // Remove(dynamic "aaa") removes a1 first, then a2
        if (!list.Remove(MakeDyn('a', 3)) || a1.List != null || list.Find("aaa") != a2) return -6;
        if (!list.Remove("aaa") || a2.List != null || list.Find("aaa") != null) return -7;
        if (list.Remove("aaa")) return -8;

        // Node mutation to null & back
        b.Value = null;
        if (list.Find(null) != b || list.FindLast(null) != nNull2) return -9;
        b.Value = MakeDyn('q', (x & 3) + 1);
        if (list.Find(null) != nNull2) return -10;

        list.Clear();
        if (list.Count != 0 || b.List != null || c.List != null || c.Value != "ccc") return -11;
        return 802;
    }

    public static int EnumerableCtors(int x) {
        // From int[]
        int[] arr = new int[] { x, ~x, 17, 0 };
        var fromArr = new LinkedList<int>(arr);
        if (fromArr.Count != 4 || fromArr.First.Value != x || fromArr.Last.Value != 0) return -1;

        // From List<int>
        var gl = new List<int>();
        gl.Add(10); gl.Add(20); gl.Add(x);
        var fromList = new LinkedList<int>(gl);
        if (fromList.Count != 3 || fromList.First.Value != 10 || fromList.Last.Value != x) return -2;

        // From another LinkedList<int> (independent copy)
        var copyInt = new LinkedList<int>(fromArr);
        fromArr.AddLast(999);
        if (copyInt.Count != 4 || fromArr.Count != 5 || copyInt.Last.Value != 0) return -3;

        // Empty array
        var emptyInt = new LinkedList<int>(new int[0]);
        if (emptyInt.Count != 0 || emptyInt.First != null) return -4;

        // From string[] including null and dynamic strings
        var sArr = new string[] { "alpha", null, MakeDyn('w', 4) };
        var fromSArr = new LinkedList<string>(sArr);
        if (fromSArr.Count != 3 || fromSArr.First.Value != "alpha" ||
            fromSArr.First.Next.Value != null || fromSArr.Last.Value != "wwww") return -5;

        // From another LinkedList<string>
        var copyStr = new LinkedList<string>(fromSArr);
        fromSArr.RemoveFirst();
        if (copyStr.Count != 3 || fromSArr.Count != 2 || copyStr.First.Value != "alpha") return -6;

        // Null collection throws ArgumentNullException("collection")
        try { _ = new LinkedList<int>((IEnumerable<int>)null); return -7; }
        catch (ArgumentNullException e) {
            if (e.ParamName != "collection" || e.HResult != unchecked((int)0x80004003)) return -8;
        }
        try { _ = new LinkedList<string>((IEnumerable<string>)null); return -9; }
        catch (ArgumentNullException e) {
            if (e.ParamName != "collection" || e.HResult != unchecked((int)0x80004003)) return -10;
        }
        return 803;
    }

    public static int CopyToAndBounds(int x) {
        var il = new LinkedList<int>();
        int[] emptyDest = new int[2];
        il.CopyTo(emptyDest, 2); // empty list at index == Length succeeds

        il.AddLast(x); il.AddLast(x ^ 3); il.AddLast(55);
        int[] dest = new int[5];
        dest[0] = 9; dest[4] = 8;
        il.CopyTo(dest, 1);
        if (dest[0] != 9 || dest[1] != x || dest[2] != (x ^ 3) || dest[3] != 55 || dest[4] != 8) return -1;

        var sl = new LinkedList<string>();
        sl.AddLast("one"); sl.AddLast((string)null); sl.AddLast(MakeDyn('t', 3));
        var sDest = new string[4];
        sDest[0] = "keep";
        sl.CopyTo(sDest, 1);
        if (sDest[0] != "keep" || sDest[1] != "one" || sDest[2] != null || sDest[3] != "ttt") return -2;

        // Null array -> ArgumentNullException("array")
        try { il.CopyTo(null, 0); return -3; }
        catch (ArgumentNullException e) {
            if (e.ParamName != "array" || e.HResult != unchecked((int)0x80004003)) return -4;
        }
        try { sl.CopyTo(null, 0); return -5; }
        catch (ArgumentNullException e) {
            if (e.ParamName != "array") return -6;
        }

        // Negative index -> ArgumentOutOfRangeException("index")
        try { il.CopyTo(dest, -1); return -7; }
        catch (ArgumentOutOfRangeException e) {
            if (e.ParamName != "index" || e.HResult != unchecked((int)0x80131502) ||
                !e.Message.Contains("must be a non-negative value")) return -8;
        }

        // index > array.Length -> ArgumentOutOfRangeException("index")
        try { il.CopyTo(dest, 6); return -9; }
        catch (ArgumentOutOfRangeException e) {
            if (e.ParamName != "index" || e.HResult != unchecked((int)0x80131502) ||
                !e.Message.Contains("Must be less than or equal to the size of the collection")) return -10;
        }

        // Insufficient space -> ArgumentException
        try { il.CopyTo(dest, 3); return -11; }
        catch (ArgumentException e) {
            if (e.HResult != unchecked((int)0x80070057) ||
                !e.Message.Contains("Insufficient space in the target location")) return -12;
        }
        try { sl.CopyTo(new string[2], 0); return -13; }
        catch (ArgumentException e) {
            if (!e.Message.Contains("Insufficient space in the target location")) return -14;
        }
        return 804;
    }

    public static int ExceptionsAndOwnership(int x) {
        var a = new LinkedList<int>();
        var b = new LinkedList<int>();

        // Empty RemoveFirst / RemoveLast -> InvalidOperationException
        try { a.RemoveFirst(); return -1; }
        catch (InvalidOperationException e) {
            if (e.Message != "The LinkedList is empty." || e.HResult != unchecked((int)0x80131509)) return -2;
        }
        try { a.RemoveLast(); return -3; }
        catch (InvalidOperationException e) {
            if (e.Message != "The LinkedList is empty.") return -4;
        }

        var na = a.AddLast(x);
        var nb = b.AddLast(~x);
        var detached = new LinkedListNode<int>(99);

        // Adding already-attached node (same list & other list)
        try { a.AddFirst(na); return -5; }
        catch (InvalidOperationException e) {
            if (e.Message != "The LinkedList node already belongs to a LinkedList.") return -6;
        }
        try { b.AddLast(na); return -7; }
        catch (InvalidOperationException e) {
            if (e.Message != "The LinkedList node already belongs to a LinkedList.") return -8;
        }
        try { a.AddBefore(na, nb); return -9; }
        catch (InvalidOperationException e) {
            if (e.Message != "The LinkedList node already belongs to a LinkedList.") return -10;
        }
        try { a.AddAfter(na, na); return -11; }
        catch (InvalidOperationException e) {
            if (e.Message != "The LinkedList node already belongs to a LinkedList.") return -12;
        }

        // Operating on node belonging to another / no list
        try { a.Remove(nb); return -13; }
        catch (InvalidOperationException e) {
            if (e.Message != "The LinkedList node does not belong to current LinkedList.") return -14;
        }
        try { a.Remove(detached); return -15; }
        catch (InvalidOperationException e) {
            if (e.Message != "The LinkedList node does not belong to current LinkedList.") return -16;
        }
        try { a.AddBefore(nb, 1); return -17; }
        catch (InvalidOperationException e) {
            if (e.Message != "The LinkedList node does not belong to current LinkedList.") return -18;
        }
        try { a.AddAfter(detached, 2); return -19; }
        catch (InvalidOperationException e) {
            if (e.Message != "The LinkedList node does not belong to current LinkedList.") return -20;
        }

        // Null node arguments -> ArgumentNullException("node")
        try { a.AddFirst((LinkedListNode<int>)null); return -21; }
        catch (ArgumentNullException e) { if (e.ParamName != "node") return -22; }
        try { a.AddLast((LinkedListNode<int>)null); return -23; }
        catch (ArgumentNullException e) { if (e.ParamName != "node") return -24; }
        try { a.Remove((LinkedListNode<int>)null); return -25; }
        catch (ArgumentNullException e) { if (e.ParamName != "node") return -26; }
        try { a.AddBefore((LinkedListNode<int>)null, 5); return -27; }
        catch (ArgumentNullException e) { if (e.ParamName != "node") return -28; }
        try { a.AddBefore(na, (LinkedListNode<int>)null); return -29; }
        catch (ArgumentNullException e) { if (e.ParamName != "node") return -30; }
        try { a.AddAfter((LinkedListNode<int>)null, detached); return -31; }
        catch (ArgumentNullException e) { if (e.ParamName != "node") return -32; }
        try { a.AddAfter(na, (LinkedListNode<int>)null); return -33; }
        catch (ArgumentNullException e) { if (e.ParamName != "node") return -34; }

        // Null receiver -> NullReferenceException
        LinkedList<int> nl = null;
        try { _ = nl.Count; return -35; } catch (NullReferenceException) {}
        LinkedListNode<string> nn = null;
        try { _ = nn.Value; return -36; } catch (NullReferenceException) {}
        var defEnum = default(LinkedList<int>.Enumerator);
        try { _ = defEnum.MoveNext(); return -37; } catch (NullReferenceException) {}

        // String list empty RemoveLast
        var sl = new LinkedList<string>();
        try { sl.RemoveLast(); return -38; }
        catch (InvalidOperationException e) {
            if (e.Message != "The LinkedList is empty.") return -39;
        }
        return 805;
    }

    public static int EnumerationAndVersion(int x) {
        var il = new LinkedList<int>();
        var sl = new LinkedList<string>();

        // Empty foreach on BOTH int and string in the same method (constrained IDisposable.Dispose!)
        int emptySum = 0;
        foreach (int v in il) emptySum += v;
        foreach (string s in sl) emptySum += (s == null ? 1 : s.Length);
        if (emptySum != 0) return -1;

        il.AddLast(x); il.AddLast(10); il.AddLast(20);
        sl.AddLast("ab"); sl.AddLast((string)null); sl.AddLast("cde");

        int intSum = 0;
        foreach (int v in il) intSum += v;
        if (intSum != unchecked(x + 30)) return -2;

        int strScore = 0;
        foreach (string s in sl) strScore = strScore * 10 + (s == null ? 7 : s.Length);
        if (strScore != 273) return -3;

        // Value-type copy semantics on Enumerator
        var e1 = il.GetEnumerator();
        if (!e1.MoveNext() || e1.Current != x) return -4;
        var e2 = e1;
        if (!e1.MoveNext() || e1.Current != 10) return -5;
        if (e2.Current != x || !e2.MoveNext() || e2.Current != 10) return -6;
        // Mutating node.Value does NOT invalidate version
        il.Last.Value = 25;
        if (!e1.MoveNext() || e1.Current != 25 || e1.MoveNext()) return -7;
        e1.Dispose();
        e2.Dispose();

        // Version check on mutation during iteration (both int & string)
        var ei = il.GetEnumerator();
        if (!ei.MoveNext()) return -8;
        il.AddLast(99);
        try { ei.MoveNext(); return -9; }
        catch (InvalidOperationException e) {
            if (e.Message != "Collection was modified after the enumerator was instantiated.") return -10;
        }

        var es = sl.GetEnumerator();
        if (!es.MoveNext()) return -11;
        sl.RemoveLast();
        try { es.MoveNext(); return -12; }
        catch (InvalidOperationException e) {
            if (e.Message != "Collection was modified after the enumerator was instantiated.") return -13;
        }
        return 806;
    }

    public static int GcRootingAndCycleReclamation(int x) {
        // 1. Live rooting of nodes & dynamic strings across GC.Collect(), then single-node removal, then Clear()
        var b1 = BuildRemovableStrings();
        GC.Collect();
        if (!b1.WList.IsAlive || !b1.WN1.IsAlive || !b1.WN2.IsAlive || !b1.WN3.IsAlive ||
            !b1.WS1.IsAlive || !b1.WS2.IsAlive || !b1.WS3.IsAlive) return -1;
        if (!CheckThreeStrings(b1.List)) return -2;

        // Remove middle node (Invalidate clears list/next/prev); GC reclaims middle node AND its string!
        RemoveMiddle(b1.List);
        GC.Collect();
        if (!b1.WList.IsAlive || !b1.WN1.IsAlive || b1.WN2.IsAlive || !b1.WN3.IsAlive) return -3;
        if (!b1.WS1.IsAlive || b1.WS2.IsAlive || !b1.WS3.IsAlive) return -4;
        if (!CheckTwoNodes(b1.List)) return -5;

        // Clear() invalidates remaining nodes; GC reclaims all nodes & strings while list stays alive
        b1.List.Clear();
        GC.Collect();
        if (!b1.WList.IsAlive || b1.WN1.IsAlive || b1.WN3.IsAlive || b1.WS1.IsAlive || b1.WS3.IsAlive) return -6;
        b1.List = null;
        GC.Collect();
        if (b1.WList.IsAlive) return -15;

        // 2. Cyclic live graph reclamation WITHOUT calling Clear()!
        var b2 = BuildCyclicStrings(x);
        GC.Collect();
        if (b2.WList.IsAlive || b2.WN1.IsAlive || b2.WN2.IsAlive || b2.WN3.IsAlive) return -7;
        if (b2.WS1.IsAlive || b2.WS2.IsAlive || b2.WS3.IsAlive) return -8;

        // 3. Detached node still held by field keeps its string alive, then dies when dropped
        var b3 = BuildDetachedNode();
        GC.Collect();
        if (!b3.WN1.IsAlive || !b3.WS1.IsAlive || !CheckDetachedNode(b3.Held)) return -9;
        b3.Held = null;
        GC.Collect();
        if (b3.WN1.IsAlive || b3.WS1.IsAlive) return -10;

        // 4. Active Enumerator keeps dropped LinkedList<string> & its nodes/strings rooted across GC.Collect()
        var b4 = new GcBox();
        var e = BuildDroppedListEnumerator(b4);
        GC.Collect();
        if (!b4.WList.IsAlive || !b4.WS1.IsAlive || !b4.WS2.IsAlive) return -11;
        if (!e.MoveNext() || e.Current != "ddddd") return -12;
        GC.Collect();
        if (!b4.WList.IsAlive || !b4.WS1.IsAlive || !b4.WS2.IsAlive || e.Current != "ddddd") return -13;
        if (!e.MoveNext() || e.Current != "eeeeee" || e.MoveNext()) return -14;
        e.Dispose();
        return 807;
    }

    public static int ObjectIdentityFieldsAndCasts(int x) {
        var il = MakeIntList(x, x ^ 7, 123);
        var sl = new LinkedList<string>();
        var sn = sl.AddLast("tag");

        // User class instance fields + static field
        var h = new Holder { IntList = il, StrList = sl, StrNode = sn };
        s_cached = il;
        GC.Collect();
        if (h.IntList != il || h.StrList != sl || h.StrNode != sn || s_cached != il) return -1;
        if (h.IntList.Count != 3 || h.StrNode.List != sl) return -2;

        // Object upcast, object[] storage, ReferenceEquals, isinst / castclass
        object oi = il;
        object os = sl;
        object on = sn;
        object[] bag = new object[] { il, sl, sn, null };
        if (!object.ReferenceEquals(bag[0], il) || !object.ReferenceEquals(bag[1], sl) ||
            !object.ReferenceEquals(bag[2], sn) || bag[3] != null) return -3;
        if (!(oi is LinkedList<int>) || (oi is LinkedList<string>) || (oi is LinkedListNode<int>)) return -4;
        if (!(os is LinkedList<string>) || (os is LinkedList<int>)) return -5;
        if (!(on is LinkedListNode<string>) || (on is LinkedListNode<int>) || (on is LinkedList<string>)) return -6;
        if ((bag[3] is LinkedList<int>) || (bag[3] is LinkedListNode<string>)) return -7;

        var backInt = (LinkedList<int>)bag[0];
        var backNode = (LinkedListNode<string>)bag[2];
        if (backInt.First.Value != x || backNode.Value != "tag") return -8;

        // Invalid cross-casts throw InvalidCastException
        try { _ = (LinkedList<string>)oi; return -9; } catch (InvalidCastException) {}
        try { _ = (LinkedList<int>)on; return -10; } catch (InvalidCastException) {}
        try { _ = (LinkedListNode<int>)on; return -11; } catch (InvalidCastException) {}
        s_cached = null;
        return 808;
    }

    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14")
            throw new Exception("Wrong runtime");
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        Console.Error.WriteLine(typeof(LinkedList<>).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var fn in new Converter<int, int>[] {
            IntCoreOps, StringCoreOps, EnumerableCtors, CopyToAndBounds,
            ExceptionsAndOwnership, EnumerationAndVersion, GcRootingAndCycleReclamation,
            ObjectIdentityFieldsAndCasts
        }) {
            Console.WriteLine($"Entry\t{fn.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, fn)));
        }
    }
}
