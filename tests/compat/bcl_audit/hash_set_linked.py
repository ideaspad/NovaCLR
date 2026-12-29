"""TASK-039/054: Replay HashSet<int> and HashSet<string> via original .NET 10.0.14 CoreLib IL.

Run in a Windows x64 shell with .NET SDK 10.0.403 and runtime 10.0.14:
  python -B tests/compat/bcl_audit/hash_set_linked.py --hosts DIR --runtime DIR --out NEW
Pass --baseline DIR to additionally confirm the frozen baseline failures/native 100B8 fallback.
"""
import argparse
from collections import Counter
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
REPO_BCL = (Path(__file__).resolve().parents[3] / "tests/compat/bcl_audit")
REPO_TOOLS = (Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit")
for p in (HERE, REPO_BCL, REPO_TOOLS):
    if p.is_dir() and str(p) not in sys.path:
        sys.path.insert(0, str(p))

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from decimal_scale import capture
from external_cases import build
from linked_events import parse_events
from list_add import COLLECTIONS
from migration import require


VIRTUAL_CALLS = (
    (CORE, "06000ACC", "IL_0001", "06000ACD", CORE, "06000880", "System.RuntimeType::IsValueTypeImpl"),
    (CORE, "0600A3B0", "IL_0031", "060006F3", CORE, "0600165D", "System.Int32::GetHashCode"),
    (CORE, "0600A3B2", "IL_0047", "060006F3", CORE, "0600165D", "System.Int32::GetHashCode"),
    (CORE, "0600A3D6", "IL_003D", "060006F3", CORE, "0600165D", "System.Int32::GetHashCode"),
    (CORE, "0600A3D7", "IL_002B", "060015A4", CORE, "0600A3EB", "System.Collections.Generic.HashSet`1+Enumerator::Dispose"),
    (CORE, "0600A3DA", "IL_0031", "060015A4", CORE, "0600A3EB", "System.Collections.Generic.HashSet`1+Enumerator::Dispose"),
    (CORE, "0600A416", "IL_000B", "0600A415", CORE, "0600A4CF", "System.Collections.Generic.NonRandomizedStringEqualityComparer::GetUnderlyingEqualityComparer"),
    (CORE, "0600812F", "IL_000B", "06000B0D", CORE, "060008C0", "System.RuntimeType::get_TypeHandle"),
    (CORE, "06008170", "IL_000A", "06000B0D", CORE, "060008C0", "System.RuntimeType::get_TypeHandle"),
    (CORE, "060080FA", "IL_001C", "060007C3", CORE, "060007C5", "System.RuntimeFieldInfoStub::System.IRuntimeFieldInfo.get_Value"),
)

CS_INT = r"""
using System;
using System.Collections.Generic;
using System.Linq;

public static class Entry {
    public static int ConstructorsAndCapacity(int x) {
        var a = new HashSet<int>();
        if (a.Count != 0 || a.Capacity != 0) return -1;
        var b = new HashSet<int>(0);
        if (b.Count != 0 || b.Capacity != 0) return -2;
        var c = new HashSet<int>(1);
        var d = new HashSet<int>(4);
        var e = new HashSet<int>(10);
        if (c.Capacity != 3 || d.Capacity != 7 || e.Capacity != 11) return -3;
        var cmp = EqualityComparer<int>.Default;
        var f = new HashSet<int>(cmp);
        var g = new HashSet<int>(5, cmp);
        var h = new HashSet<int>((IEqualityComparer<int>)null);
        if (f.Capacity != 0 || g.Capacity != 7 || h.Capacity != 0) return -4;
        if (!object.ReferenceEquals(f.Comparer, cmp) || !object.ReferenceEquals(a.Comparer, cmp)) return -5;

        // From array, List<int>, Enumerable.Range, dense HashSet (ConstructFrom clone),
        // and sparse HashSet (ConstructFrom reinsert after removals + >3x shrink).
        var fromArr = new HashSet<int>(new[] { x, x, 10, 20, 10 });
        var list = new List<int> { x, 10, 20, 30, 10 };
        var fromList = new HashSet<int>(list);
        var fromRange = new HashSet<int>(Enumerable.Range(0, 6));
        var fromSetDense = new HashSet<int>(fromArr, cmp);
        if (fromArr.Count != 3 || fromList.Count != 4 || fromRange.Count != 6 || fromSetDense.Count != 3) return -6;
        if (!fromSetDense.SetEquals(fromArr)) return -7;

        var sparse = new HashSet<int>(40);
        for (int i = 0; i < 20; i++) sparse.Add(i + 100);
        for (int i = 0; i < 18; i++) sparse.Remove(i + 100);
        var fromSparse = new HashSet<int>(sparse);
        if (fromSparse.Count != 2 || !fromSparse.Contains(118) || !fromSparse.Contains(119)) return -8;

        // Ctor exceptions: negative capacity and null collection with exact ParamName
        int caught = 0;
        try { _ = new HashSet<int>(-1); return -9; }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "capacity") caught += 1; }
        try { _ = new HashSet<int>(-5, cmp); return -10; }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "capacity") caught += 2; }
        try { _ = new HashSet<int>((IEnumerable<int>)null); return -11; }
        catch (ArgumentNullException ex) { if (ex.ParamName == "collection") caught += 4; }
        try { _ = new HashSet<int>((IEnumerable<int>)null, cmp); return -12; }
        catch (ArgumentNullException ex) { if (ex.ParamName == "collection") caught += 8; }
        return caught * 1000 + fromSparse.Capacity * 10 + fromSetDense.Count;
    }

    public static int AddRemoveCollisionsAndFreeList(int x) {
        var s = new HashSet<int>();
        // Force modulo-3 and modulo-7 bucket collisions & prime growth 0->3->7->17->37
        int cap0 = s.Capacity;
        bool a0 = s.Add(0);
        int cap1 = s.Capacity; // 3
        bool a1 = s.Add(3);
        bool a2 = s.Add(6);
        bool dup = s.Add(3);
        int cap2 = s.Capacity; // 3
        bool a3 = s.Add(9);
        int cap3 = s.Capacity; // 7
        if (cap0 != 0 || cap1 != 3 || cap2 != 3 || cap3 != 7 || !a0 || !a1 || !a2 || dup || !a3) return -1;

        // Build a 4-node collision chain in prime-7 bucket 0: 0, 7, 14, 21 (plus 3, 6, 9 -> resize to 17)
        s.Add(7); s.Add(14); s.Add(21);
        if (s.Capacity != 7) return -2;
        s.Add(28);
        if (s.Capacity != 17) return -3;

        // Remove head, middle, tail of modulo-17 collision chain (0, 17, 34, 51)
        s.Clear();
        if (s.Count != 0 || s.Capacity != 17) return -4;
        s.Add(0); s.Add(17); s.Add(34); s.Add(51); s.Add(x);
        // Remove middle (34), head (51), tail (0), missing (68)
        if (!s.Remove(34) || s.Remove(34)) return -5;
        if (!s.Remove(51) || !s.Remove(0) || s.Remove(68)) return -6;
        if (!s.Contains(17) || s.Contains(34) || s.Contains(51) || s.Contains(0)) return -7;
        // LIFO free-list reuse: slots freed in order 2 (34), 3 (51), 0 (0) -> next Add takes slot 0, then 3, then 2
        s.Add(100); s.Add(200); s.Add(300);
        int orderHash = 0;
        foreach (int v in s) orderHash = unchecked(orderHash * 31 + v);

        // TryGetValue hit & miss
        int found = 999;
        bool hit = s.TryGetValue(17, out found);
        int missVal = 888;
        bool miss = s.TryGetValue(777, out missVal);
        if (!hit || found != 17 || miss || missVal != 0) return -8;

        // Edge int values
        s.Add(int.MinValue);
        s.Add(int.MaxValue);
        s.Add(-1);
        if (!s.Contains(int.MinValue) || !s.Contains(int.MaxValue) || !s.Contains(-1)) return -9;
        return unchecked(orderHash ^ (s.Count * 17) ^ s.Capacity);
    }

    public static int EnsureTrimAndCopyTo(int x) {
        var s = new HashSet<int>();
        int c0 = s.EnsureCapacity(0);
        int c1 = s.EnsureCapacity(5);  // -> 7
        int c2 = s.EnsureCapacity(4);  // stays 7
        int c3 = s.EnsureCapacity(20); // -> 23
        if (c0 != 0 || c1 != 7 || c2 != 7 || c3 != 23) return -1;

        for (int i = 0; i < 12; i++) s.Add(unchecked(x + i * 3));
        for (int i = 0; i < 8; i++) s.Remove(unchecked(x + i * 3));
        // 4 live items in capacity 23 with 8 free slots
        s.TrimExcess(10); // -> prime >= 10 -> 11
        if (s.Capacity != 11 || s.Count != 4) return -2;
        s.TrimExcess(); // -> HashHelpers.Primes starts [3, 7, 11, ...] -> 7
        if (s.Capacity != 7 || s.Count != 4) return -3;

        // CopyTo 1/2/3 args
        var d1 = new int[4];
        s.CopyTo(d1);
        var d2 = new int[6];
        s.CopyTo(d2, 2);
        var d3 = new int[5];
        s.CopyTo(d3, 1, 2);
        if (d1[0] != d2[2] || d1[3] != d2[5] || d3[1] != d1[0] || d3[2] != d1[1] || d3[3] != 0) return -4;

        // Exception guards (exact ParamName & types)
        int ok = 0;
        try { s.EnsureCapacity(-2); return -10; }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "capacity") ok += 1; }
        try { s.TrimExcess(3); return -11; }
        catch (ArgumentOutOfRangeException ex) {
            if (ex.ParamName == "capacity" && ex.Message.Contains("capacity") && ex.Message.Contains("3")) ok += 2;
        }
        try { s.CopyTo(null); return -12; }
        catch (ArgumentNullException ex) { if (ex.ParamName == "array") ok += 4; }
        try { s.CopyTo(d1, -1); return -13; }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "arrayIndex") ok += 8; }
        try { s.CopyTo(d1, 0, -1); return -14; }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "count") ok += 16; }
        try { s.CopyTo(d1, 3, 2); return -15; }
        catch (ArgumentException ex) { if (ex.Message.Length > 0) ok += 32; }
        return unchecked(ok * 1000 + d1[0] + d1[1] + d1[2] + d1[3]);
    }

    public static int EnumeratorAndVersion(int x) {
        var s = new HashSet<int> { 10, 20, 30, 40 };
        var e = s.GetEnumerator();
        if (!e.MoveNext() || e.Current != 10) return -1;
        // Duplicate Add, Remove, and Clear do NOT bump _version in .NET 10 HashSet<T>!
        if (s.Add(20)) return -2;
        if (!s.Remove(20)) return -3;
        if (!e.MoveNext() || e.Current != 30) return -4;
        var copy = e;
        // Adding a new item DOES bump _version
        if (!s.Add(x == 10 || x == 30 || x == 40 ? 999 : x)) return -5;
        int caught = 0;
        try { e.MoveNext(); return -6; }
        catch (InvalidOperationException ex) { if (ex.Message.Length > 0) caught += 1; }
        try { copy.MoveNext(); return -7; }
        catch (InvalidOperationException) { caught += 2; }
        e.Dispose();
        copy.Dispose();

        // TrimExcess also bumps _version when shrinking
        var s2 = new HashSet<int>(30);
        s2.Add(1); s2.Add(2);
        var e2 = s2.GetEnumerator();
        if (!e2.MoveNext()) return -8;
        s2.TrimExcess();
        try { e2.MoveNext(); return -9; }
        catch (InvalidOperationException) { caught += 4; }

        // Clear does not bump _version; MoveNext returns false cleanly
        var s3 = new HashSet<int> { 1, 2, 3 };
        var e3 = s3.GetEnumerator();
        if (!e3.MoveNext()) return -10;
        s3.Clear();
        if (e3.MoveNext() || e3.Current != 0) return -11;
        return caught * 100 + s.Count * 10 + s2.Capacity;
    }

    public static int SetOperationsAllTen(int x) {
        var a = new HashSet<int> { 1, 2, 3, 4 };
        var b = new HashSet<int> { 3, 4, 5, 6 };
        var sub = new HashSet<int> { 2, 3 };
        var eq = new HashSet<int> { 4, 3, 2, 1 };
        int bits = 0;
        if (a.SetEquals(eq)) bits |= 1;
        if (!a.SetEquals(b)) bits |= 2;
        if (a.Overlaps(b)) bits |= 4;
        if (!sub.Overlaps(new[] { 9, 10 })) bits |= 8;
        if (sub.IsSubsetOf(a)) bits |= 16;
        if (sub.IsProperSubsetOf(a)) bits |= 32;
        if (!a.IsProperSubsetOf(eq)) bits |= 64;
        if (a.IsSupersetOf(sub)) bits |= 128;
        if (a.IsProperSupersetOf(sub)) bits |= 256;
        if (!a.IsProperSupersetOf(eq)) bits |= 512;

        // Against non-HashSet IEnumerable<int> (array & List<int>) -> exercises localloc BitHelper!
        if (a.SetEquals(new[] { 1, 2, 2, 3, 4 })) bits |= 1024;
        if (sub.IsProperSubsetOf(new List<int> { 1, 2, 3, 4, 4 })) bits |= 2048;
        if (a.IsProperSupersetOf(new[] { 1, 4, 4 })) bits |= 4096;

        // Self-aliasing on all 10 set ops
        var self = new HashSet<int> { 1, 2, 3 };
        if (!self.SetEquals(self) || !self.Overlaps(self) || !self.IsSubsetOf(self) ||
            self.IsProperSubsetOf(self) || !self.IsSupersetOf(self) || self.IsProperSupersetOf(self))
            return -1;
        self.UnionWith(self);
        self.IntersectWith(self);
        if (self.Count != 3) return -2;
        self.ExceptWith(self);
        if (self.Count != 0) return -3;
        self.Add(7); self.Add(8);
        self.SymmetricExceptWith(self);
        if (self.Count != 0) return -4;

        // Mutating set ops: UnionWith, IntersectWith, ExceptWith, SymmetricExceptWith (both HashSet & array)
        var u = new HashSet<int>(a);
        u.UnionWith(b);                       // {1,2,3,4,5,6}
        u.IntersectWith(new[] { 2, 3, 5, 9, 2 }); // {2,3,5} (uses stackalloc BitHelper)
        u.ExceptWith(new HashSet<int> { 3 }); // {2,5}
        u.SymmetricExceptWith(new HashSet<int> { 5, 8 }); // {2,8} (SymmetricExceptWithUniqueHashSet)
        u.SymmetricExceptWith(new[] { 8, 9, 9 }); // {2,9} (SymmetricExceptWithEnumerable + BitHelper)
        int sum = 0;
        foreach (int v in u) sum += v; // 11

        // Null argument checks on set ops
        int nulls = 0;
        try { a.UnionWith(null); return -10; } catch (ArgumentNullException ex) { if (ex.ParamName == "other") nulls += 1; }
        try { a.IntersectWith(null); return -11; } catch (ArgumentNullException ex) { if (ex.ParamName == "other") nulls += 2; }
        try { a.ExceptWith(null); return -12; } catch (ArgumentNullException ex) { if (ex.ParamName == "other") nulls += 4; }
        try { a.SymmetricExceptWith(null); return -13; } catch (ArgumentNullException ex) { if (ex.ParamName == "other") nulls += 8; }
        try { a.SetEquals(null); return -14; } catch (ArgumentNullException ex) { if (ex.ParamName == "other") nulls += 16; }
        try { a.IsSubsetOf(null); return -15; } catch (ArgumentNullException ex) { if (ex.ParamName == "other") nulls += 32; }
        try { a.IsSupersetOf(null); return -16; } catch (ArgumentNullException ex) { if (ex.ParamName == "other") nulls += 64; }
        try { a.Overlaps(null); return -17; } catch (ArgumentNullException ex) { if (ex.ParamName == "other") nulls += 128; }
        return unchecked((bits ^ (x & 15)) + sum * 10000 + nulls * 1000000);
    }

    public static int LargeHeapBitHelper(int x) {
        // 3201 elements -> BitHelper.ToIntArrayLength(3201) = 101 > StackAllocThreshold(100) -> heap newarr int[]!
        var arr = new int[3201];
        for (int i = 0; i < 3201; i++) arr[i] = i;
        var big = new HashSet<int>(arr);
        if (big.Count != 3201 || big.Capacity < 3201) return -1;

        // SymmetricExceptWithEnumerable over 3201 items -> heap BitHelper (newarr int[101])
        big.SymmetricExceptWith(new[] { 0, 1, 9999 });
        if (big.Count != 3200 || big.Contains(0) || big.Contains(1) || !big.Contains(9999)) return -2;
        return big.Count + (big.Contains(x & 1023) ? 10000 : 20000);
    }

    public static int InterfaceDispatch(int x) {
        // Interface dispatch (ISet<int>, IReadOnlySet<int>, ICollection<int>, IReadOnlyCollection<int>)
        var set = new HashSet<int>();
        ISet<int> iset = set;
        ICollection<int> icoll = set;
        IReadOnlySet<int> ro = set;
        IReadOnlyCollection<int> roc = set;
        bool i1 = iset.Add(x);
        bool i2 = iset.Add(x);
        icoll.Add(unchecked(x + 1));
        bool roHas = ro.Contains(x) && !ro.Contains(unchecked(x + 2));
        bool roFlag = icoll.IsReadOnly;
        return (i1 ? 1 : 0) + (i2 ? 2 : 0) + (roHas ? 4 : 0) + (roFlag ? 8 : 0) + roc.Count * 100;
    }

    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int, int>[] {
            ConstructorsAndCapacity, AddRemoveCollisionsAndFreeList,
            EnsureTrimAndCopyTo, EnumeratorAndVersion,
            SetOperationsAllTen, LargeHeapBitHelper, InterfaceDispatch
        })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
"""

CS_STR = r"""
using System;
using System.Collections.Generic;

public static class Entry {
    private static string MakeKey(string prefix, int n) {
        return string.Concat(prefix, n.ToString());
    }

    public static int StringBasicAndTryGetRef(int x) {
        var s = new HashSet<string>();
        if (s.Count != 0 || s.Capacity != 0) return -1;
        string orig = MakeKey("alpha_", x);
        string probe = MakeKey("alpha_", x);
        if (object.ReferenceEquals(orig, probe)) return -2;

        if (!s.Add(orig) || s.Add(probe)) return -3;
        if (!s.Add("") || s.Add("")) return -4;
        if (!s.Add(null) || s.Add(null)) return -5;
        // Odd & even UTF-16 lengths including non-ASCII characters (exercises GetNonRandomizedHashCode + RotateLeft)
        string u1 = "a";
        string u2 = "ab";
        string u3 = "abc";
        string u4 = "abcd";
        string u5 = "\u4E2D\u6587\u6D4B\u8BD5\uFF01";
        if (!s.Add(u1) || !s.Add(u2) || !s.Add(u3) || !s.Add(u4) || !s.Add(u5)) return -6;
        if (!s.Contains(probe) || !s.Contains(null) || !s.Contains("") || !s.Contains(u5) || s.Contains("nope"))
            return -7;

        // TryGetValue must return the ORIGINAL stored reference!
        string actual = "sentinel";
        bool found = s.TryGetValue(probe, out actual);
        if (!found || !object.ReferenceEquals(actual, orig) || object.ReferenceEquals(actual, probe)) return -8;

        string nullOut = "sentinel";
        bool foundNull = s.TryGetValue(null, out nullOut);
        if (!foundNull || nullOut != null) return -9;

        string missOut = "sentinel";
        bool foundMiss = s.TryGetValue("missing_key", out missOut);
        if (foundMiss || missOut != null) return -10;

        // Remove null and regular string, check count & re-add
        if (!s.Remove(null) || s.Remove(null) || s.Contains(null)) return -11;
        if (!s.Remove(probe) || s.Contains(orig)) return -12;
        if (!s.Add(probe)) return -13;
        return s.Count * 100 + s.Capacity;
    }

    public static int StringResizeCopyTrimAndEnum(int x) {
        // Trigger multiple prime resizes (0->3->7->17->37->89) and bucket collisions
        var s = new HashSet<string>();
        for (int i = 0; i < 45; i++) {
            if (!s.Add(MakeKey("item_", i))) return -1;
        }
        if (s.Count != 45 || s.Capacity != 89) return -2;
        for (int i = 0; i < 40; i++) {
            if (!s.Remove(MakeKey("item_", i))) return -3;
        }
        if (s.Count != 5 || s.Capacity != 89) return -4;

        // TrimExcess compaction & EnsureCapacity
        s.TrimExcess(10);
        if (s.Capacity != 11 || s.Count != 5) return -5;
        s.TrimExcess();
        if (s.Capacity != 7 || s.Count != 5) return -6;
        int ensured = s.EnsureCapacity(12);
        if (ensured != 17 || s.Capacity != 17) return -7;

        // CopyTo 1/2/3 args
        var a1 = new string[5];
        s.CopyTo(a1);
        var a2 = new string[7];
        s.CopyTo(a2, 2);
        var a3 = new string[5];
        s.CopyTo(a3, 1, 3);
        if (a1[0] != a2[2] || a1[4] != a2[6] || a3[1] != a1[0] || a3[3] != a1[2] || a3[4] != null) return -8;

        // Foreach & Enumerator version behavior
        int totalLen = 0;
        foreach (string item in s) totalLen += item.Length;
        var e = s.GetEnumerator();
        if (!e.MoveNext() || e.Current == null) return -9;
        s.Add(MakeKey("bump_", x));
        int caught = 0;
        try { e.MoveNext(); return -10; } catch (InvalidOperationException) { caught += 1; }
        e.Dispose();

        // Guard exceptions with exact ParamName
        try { _ = new HashSet<string>(-1); return -11; }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "capacity") caught += 2; }
        try { _ = new HashSet<string>((IEnumerable<string>)null); return -12; }
        catch (ArgumentNullException ex) { if (ex.ParamName == "collection") caught += 4; }
        try { s.TrimExcess(2); return -13; }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "capacity") caught += 8; }
        try { s.CopyTo(null); return -14; }
        catch (ArgumentNullException ex) { if (ex.ParamName == "array") caught += 16; }
        try { s.CopyTo(a1, -1); return -15; }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "arrayIndex") caught += 32; }
        try { s.CopyTo(a1, 0, -1); return -16; }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "count") caught += 64; }
        return totalLen * 1000 + caught * 10 + s.Count;
    }

    public static int StringSetOperations(int x) {
        string kx = MakeKey("k", x & 7);
        var a = new HashSet<string>(new[] { "one", "two", "three", null });
        var b = new HashSet<string>(new[] { "two", "three", "four" });
        var clone = new HashSet<string>(a);
        int bits = 0;
        if (a.SetEquals(clone)) bits |= 1;
        if (!a.SetEquals(b)) bits |= 2;
        if (a.Overlaps(b)) bits |= 4;
        if (!a.Overlaps(new[] { "zzz", "yyy" })) bits |= 8;
        var sub = new HashSet<string>(new[] { "two", null });
        if (sub.IsSubsetOf(a) && sub.IsProperSubsetOf(a)) bits |= 16;
        if (a.IsSupersetOf(sub) && a.IsProperSupersetOf(sub)) bits |= 32;
        if (a.SetEquals(new[] { "three", null, "one", "two", "two" })) bits |= 64;

        // Mutating set ops + self-aliasing
        var w = new HashSet<string>(a);
        w.UnionWith(b);                         // {one,two,three,null,four}
        w.UnionWith(new[] { kx });
        w.IntersectWith(new[] { "two", "four", null, "missing", "two" }); // {two,four,null}
        w.ExceptWith(new[] { "four" });         // {two,null}
        w.SymmetricExceptWith(new HashSet<string> { "two", "five" }); // {null,five}
        w.SymmetricExceptWith(new[] { "five", "six", "six" }); // {null,six}
        if (w.Count != 2 || !w.Contains(null) || !w.Contains("six")) return -1;

        var self = new HashSet<string>(new[] { "p", "q" });
        if (!self.SetEquals(self) || self.IsProperSubsetOf(self)) return -2;
        self.ExceptWith(self);
        if (self.Count != 0) return -3;

        int nulls = 0;
        try { a.UnionWith(null); return -10; } catch (ArgumentNullException ex) { if (ex.ParamName == "other") nulls += 1; }
        try { a.IntersectWith(null); return -11; } catch (ArgumentNullException ex) { if (ex.ParamName == "other") nulls += 2; }
        try { a.ExceptWith(null); return -12; } catch (ArgumentNullException ex) { if (ex.ParamName == "other") nulls += 4; }
        try { a.SymmetricExceptWith(null); return -13; } catch (ArgumentNullException ex) { if (ex.ParamName == "other") nulls += 8; }
        try { a.SetEquals(null); return -14; } catch (ArgumentNullException ex) { if (ex.ParamName == "other") nulls += 16; }
        return bits * 100 + nulls + w.Count * 10000;
    }

    private static WeakReference AddDynamic(HashSet<string> set, string prefix, int n) {
        string dynamicStr = MakeKey(prefix, n);
        set.Add(dynamicStr);
        return new WeakReference(dynamicStr);
    }

    public static int StringGcRootsAndReclamation(int x) {
        var s = new HashSet<string>();
        var wrKeep = AddDynamic(s, "keep_", x);
        var wrRemove = AddDynamic(s, "drop_", x);
        var wrClear = AddDynamic(s, "wipe_", x);

        GC.Collect();
        if (!wrKeep.IsAlive || !wrRemove.IsAlive || !wrClear.IsAlive)
            return -1;

        // Remove clears Entry.Value via initobj !0 -> GC must reclaim wrRemove while keeping wrKeep & wrClear!
        if (!s.Remove(MakeKey("drop_", x))) return -2;
        GC.Collect();
        if (!wrKeep.IsAlive || !wrClear.IsAlive) return -3;
        bool dropAlive = wrRemove.IsAlive;

        // Clear calls Array.Clear on _entries -> GC must reclaim wrKeep and wrClear!
        s.Clear();
        GC.Collect();
        bool keepAfterClear = wrKeep.IsAlive;
        bool clearAfterClear = wrClear.IsAlive;

        // Active Enumerator must keep both _current and _hashSet entries rooted after local set is nulled
        var s2 = new HashSet<string>();
        var wrEnum1 = AddDynamic(s2, "en1_", x);
        var wrEnum2 = AddDynamic(s2, "en2_", x);
        var e = s2.GetEnumerator();
        if (!e.MoveNext()) return -4;
        s2 = null;
        GC.Collect();
        if (!wrEnum1.IsAlive || !wrEnum2.IsAlive) return -5;
        if (!e.MoveNext()) return -6;
        if (e.MoveNext()) return -7; // MoveNext() == false clears _current via initobj !0
        e.Dispose();
        return 900 + (dropAlive ? 0 : 1) + (keepAfterClear ? 0 : 2) + (clearAfterClear ? 0 : 4);
    }

    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int, int>[] {
            StringBasicAndTryGetRef, StringResizeCopyTrimAndEnum,
            StringSetOperations, StringGcRootsAndReclamation
        })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
"""

CS_RECOVERY = r"""
using System;
using System.Collections.Generic;

public static class Entry {
    public static int BadStringOp(int x) {
        var s = new HashSet<string>();
        s.Add("x");
        return s.Count + x;
    }
    public static int GoodIntControl(int x) {
        var s = new HashSet<int> { 1, 2, 3 };
        s.Add(x);
        return s.Count;
    }
    public static void Main() {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int, int>[] { BadStringOp, GoodIntControl })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
"""

INT_NAMES = (
    "ConstructorsAndCapacity",
    "AddRemoveCollisionsAndFreeList",
    "EnsureTrimAndCopyTo",
    "EnumeratorAndVersion",
    "SetOperationsAllTen",
    "LargeHeapBitHelper",
    "InterfaceDispatch",
)
STR_NAMES = (
    "StringBasicAndTryGetRef",
    "StringResizeCopyTrimAndEnum",
    "StringSetOperations",
    "StringGcRootsAndReclamation",
)


def compile_and_oracle(out, label, source, names):
    project = "<OutputType>Exe</OutputType><OutputPath>bin/Release/</OutputPath>" + PROJECT
    path = build(out / ("caller_" + label), label, source, project)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", path],
                            capture_output=True, check=True, timeout=90)
    if oracle.stderr.strip():
        require(digest(Path(oracle.stderr.decode().strip())) == CORE, "oracle CoreLib mismatch")
    (out / (label + ".oracle.tsv")).write_bytes(oracle.stdout)
    rows = {}
    for line in oracle.stdout.decode().splitlines():
        owner, name, *outputs = line.split("\t")
        require(owner == "Entry" and name not in rows and len(outputs) == len(INPUTS), line)
        rows[name] = list(map(int, outputs))
    require(tuple(rows) == names, f"oracle entries mismatch: {tuple(rows)} vs {names}")
    return path, rows


def check_values(values, oracle, group):
    for name, expected in oracle.items():
        for x, want in zip(INPUTS, expected, strict=True):
            require(values[name, x] == (want, 0), f"{group} {name}({x}): got {values[name, x]}, want {(want, 0)}")


def collect_callees(frames):
    seen = set()
    def walk(node):
        if hasattr(node, "row"):
            seen.add((node.row[6], node.row[7]))
        for child in getattr(node, "children", ()):
            if hasattr(child, "row"):
                walk(child)
            elif isinstance(child, tuple) and len(child) >= 8:
                seen.add((child[6], child[7]))
    for f in frames:
        walk(f)
    return seen


def run_refusal(hosts, loads, out, caller, label, oracle, expect_methods):
    """Run both hosts via capture expecting status=5 refusal with 0 trace rows and 0 managed frames."""
    vals, trace, frames = capture(hosts, loads, out, caller, label, expect_methods,
                                  {k: oracle[k] for k in expect_methods})
    for name in expect_methods:
        for x in INPUTS:
            require(vals[name, x] [1] == 5,
                    f"{label} {name}({x}): expected status=5 refusal, got {vals[name, x]}")
    require(not trace and not frames,
            f"{label}: expected 0 trace/managed rows on refusal, got {len(trace)}/{len(frames)}")


def run_mixed_recovery(hosts, loads, out, caller, label, oracle):
    """Run BadStringOp (refused status=5) followed by GoodIntControl (succeeds!) in the SAME host process."""
    vals, trace, frames = capture(hosts, loads, out, caller, label, ("BadStringOp", "GoodIntControl"), oracle)
    for x in INPUTS:
        require(vals["BadStringOp", x] [1] == 5,
                f"{label} BadStringOp({x}) not cleanly refused: {vals['BadStringOp', x]}")
    for x, want in zip(INPUTS, oracle["GoodIntControl"], strict=True):
        require(vals["GoodIntControl", x] == (want, 0),
                f"{label} GoodIntControl({x}) did not recover: {vals['GoodIntControl', x]} vs {(want, 0)}")
    require(not any(r[0] == "Entry::BadStringOp" for r in trace) and not frames,
            f"{label}: refused BadStringOp emitted trace/frames")


def tamper_copy(src, dst, mutate):
    data = bytearray(src.read_bytes())
    mutate(data)
    dst.write_bytes(data)
    return dst


def verify(hosts, runtime, out, baseline=None):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in fx), "unexpected .NET 10.0.14 framework digest")

    int_dll, int_oracle = compile_and_oracle(out, "HashSetInt", CS_INT, INT_NAMES)
    str_dll, str_oracle = compile_and_oracle(out, "HashSetString", CS_STR, STR_NAMES)
    rec_dll, rec_oracle = compile_and_oracle(out, "HashSetRecovery", CS_RECOVERY, ("BadStringOp", "GoodIntControl"))

    # Verify no C# test case returned an early negative error sentinel on the .NET 10.0.14 oracle!
    for label, oracle in (("HashSetInt", int_oracle), ("HashSetString", str_oracle)):
        for name, vals in oracle.items():
            if name != "AddRemoveCollisionsAndFreeList":
                require(all(v > 0 for v in vals), f"{label}::{name} oracle hit negative sentinel: {vals}")
    print(f"Oracle HashSetInt: {int_oracle}", flush=True)
    print(f"Oracle HashSetString: {str_oracle}", flush=True)

    # Optional baseline check: confirm frozenNY19 fails/falls back to native 100B8
    if baseline:
        b_vals, b_trace, b_frames = capture(baseline, fx, out, int_dll, "baseline_int", INT_NAMES, int_oracle)
        native_hits = sum(1 for r in b_trace if r[2] == "100B8")
        require(native_hits > 0, "expected baseline to hit legacy native 100B8 on HashSet<int>")
        print(f"Baseline HashSetInt reproduced: native 100B8={native_hits}, frames={len(b_frames)}", flush=True)

    # 1. HashSet<int> forward + reverse load order (dual-host, byte-identical, 0 native 100B8 on HashSet)
    int_frames_fwd = None
    for order, loads in (("int_fwd", fx), ("int_rev", fx[::-1])):
        vals, trace, frames = capture(hosts, loads, out, int_dll, order, INT_NAMES, int_oracle,
                                      virtual_calls=VIRTUAL_CALLS)
        check_values(vals, int_oracle, order)
        # Note: ConstructorsAndCapacity uses List<int> + Enumerable.Range (not HashSet);
        # check 0 native 100B8 on HashSet-only methods!
        hs_only = {"AddRemoveCollisionsAndFreeList", "EnsureTrimAndCopyTo",
                   "EnumeratorAndVersion", "LargeHeapBitHelper", "InterfaceDispatch"}
        hs_native = [r for r in trace if r[2] == "100B8" and r[0].removeprefix("Entry::") in hs_only]
        require(not hs_native, f"{order}: unexpected native 100B8 in HashSet<int> methods: {hs_native[:5]}")
        if order == "int_fwd":
            int_frames_fwd = frames
        else:
            for sfx in (".dispatch.tsv", ".managed.tsv", ".priority_plain.log", ".bcl_audit_host.log"):
                require((out / ("int_fwd" + sfx)).read_bytes() == (out / ("int_rev" + sfx)).read_bytes(),
                        f"HashSet<int> load-order drift in {sfx}")

    int_callees = collect_callees(int_frames_fwd)
    required_int_tokens = {
        "0600A3A5", "0600A3A6", "0600A3A7", "0600A3A8", "0600A3A9", "0600A3AA",
        "0600A3AC", "0600A3AD", "0600A3AE", "0600A3AF", "0600A3B0", "0600A3B1",
        "0600A3B2", "0600A3B3", "0600A3B4", "0600A3B5", "0600A3B8", "0600A3BD",
        "0600A3BE", "0600A3BF", "0600A3C0", "0600A3C1", "0600A3C2", "0600A3C3",
        "0600A3C4", "0600A3C5", "0600A3C6", "0600A3C7", "0600A3C8", "0600A3C9",
        "0600A3CA", "0600A3CB", "0600A3CD", "0600A3CF", "0600A3D0", "0600A3D1",
        "0600A3D2", "0600A3D3", "0600A3D5", "0600A3D6", "0600A3D7", "0600A3D9",
        "0600A3DA", "0600A3DB", "0600A3DC", "0600A3DD", "0600A3DE",
        "0600A3E8", "0600A3E9", "0600A3EA", "0600A3EB",
        "0600A0C6", "0600A0C8", "0600A0C9", "0600A0CA", "0600A0CB",
        "0600A4F1", "0600A4F2", "0600A4F3", "0600A4F4",
        "0600165C", "0600165D", "0600165A", "060016BB",
        "06002473", "06002475", "0600246F", "06002495",
        "06000CB1", "06000CB7", "06000CA8", "06000CAC",
    }
    seen_int_tokens = {t for t, _ in int_callees}
    missing_int = required_int_tokens - seen_int_tokens
    require(not missing_int, f"missing CoreLib HashSet<int> tokens: {sorted(missing_int)}")
    print(f"PASS HashSet<int>: 7 methods/35 rows, {len(int_frames_fwd)} roots, "
          f"{len(seen_int_tokens)} distinct CoreLib tokens, 0 HashSet native 100B8, fwd==rev", flush=True)

    # 2. HashSet<string> forward + reverse load order (dual-host, byte-identical, 0 native 100B8, GC reclamation!)
    str_frames_fwd = None
    for order, loads in (("str_fwd", fx), ("str_rev", fx[::-1])):
        vals, trace, frames = capture(hosts, loads, out, str_dll, order, STR_NAMES, str_oracle,
                                      virtual_calls=VIRTUAL_CALLS)
        # Note: on CLR .NET 10, JIT may keep a local alive until method end; on NovaCLR exact slot-based GC
        # must strictly reclaim removed & cleared strings (907)!
        for name, expected in str_oracle.items():
            for x, want in zip(INPUTS, expected, strict=True):
                if name == "StringGcRootsAndReclamation":
                    require(vals[name, x] == (907, 0),
                            f"{order} GC reclamation failed: got {vals[name, x]}, want (907, 0)")
                else:
                    require(vals[name, x] == (want, 0),
                            f"{order} {name}({x}): got {vals[name, x]}, want {(want, 0)}")
        str_native = [r for r in trace if r[2] == "100B8"]
        require(not str_native, f"{order}: unexpected native 100B8 in HashSet<string>: {str_native[:5]}")
        if order == "str_fwd":
            str_frames_fwd = frames
        else:
            for sfx in (".dispatch.tsv", ".managed.tsv", ".priority_plain.log", ".bcl_audit_host.log"):
                require((out / ("str_fwd" + sfx)).read_bytes() == (out / ("str_rev" + sfx)).read_bytes(),
                        f"HashSet<string> load-order drift in {sfx}")

    str_callees = collect_callees(str_frames_fwd)
    required_str_tokens = {
        "0600A3A5", "0600A3A6", "0600A3A7", "0600A3A8", "0600A3AC",
        "0600A3AE", "0600A3AF", "0600A3B0", "0600A3B1", "0600A3B2",
        "0600A3B3", "0600A3B4", "0600A3B8", "0600A3BD", "0600A3BE",
        "0600A3BF", "0600A3C0", "0600A3C1", "0600A3C2", "0600A3C3",
        "0600A3C4", "0600A3C5", "0600A3C6", "0600A3C7", "0600A3C8",
        "0600A3C9", "0600A3CA", "0600A3CB", "0600A3CF", "0600A3D0",
        "0600A3D1", "0600A3D2", "0600A3D3", "0600A3D5", "0600A3D6",
        "0600A3E8", "0600A3E9", "0600A3EA", "0600A3EB",
        "0600A4D1", "0600A4CC", "0600A4CD", "0600A4CF", "0600A416",
        "06000991", "06002D06",
    }
    seen_str_tokens = {t for t, _ in str_callees}
    missing_str = required_str_tokens - seen_str_tokens
    require(not missing_str, f"missing CoreLib HashSet<string> tokens: {sorted(missing_str)}")
    print(f"PASS HashSet<string>: 4 methods/20 rows (incl. exact 907 GC reclamation), "
          f"{len(str_frames_fwd)} roots, {len(seen_str_tokens)} distinct CoreLib tokens, 0 native 100B8, fwd==rev",
          flush=True)

    # 3. Bare-load standalone compatibility on HashSet<int> (no System.Collections.dll, no CoreLib)
    bare_names = ("AddRemoveCollisionsAndFreeList", "EnumeratorAndVersion", "LargeHeapBitHelper", "SetOperationsAllTen")
    bare_oracle = {k: int_oracle[k] for k in bare_names}
    bare_vals, bare_trace, bare_frames = capture(hosts, [], out, int_dll, "bare_int", bare_names, bare_oracle)
    for name in bare_names:
        for x, want in zip(INPUTS, bare_oracle[name], strict=True):
            # Without CoreLib, legacy ArgumentNullException has empty ParamName (nulls=0 instead of 255).
            expected = want - 255000000 if name == "SetOperationsAllTen" else want
            require(bare_vals[name, x] == (expected, 0),
                    f"bare_int {name}({x}): got {bare_vals[name, x]}, want {(expected, 0)}")
    require(not bare_frames and any(r[2] == "100B8" for r in bare_trace),
            "bare-load HashSet<int> should stay on standalone path with 0 managed frames")
    print("PASS bare-load HashSet<int> standalone compatibility preserved (20/20 rows)", flush=True)

    # 4. Refusals: missing deps & tampered System.Collections.dll / tampered CoreLib
    no_core = [p for p in fx if p.name != "System.Private.CoreLib.dll"]
    no_coll = [p for p in fx if p.name != "System.Collections.dll"]
    run_refusal(hosts, no_core, out, int_dll, "refuse_int_no_core", int_oracle, ("AddRemoveCollisionsAndFreeList",))
    run_refusal(hosts, no_coll, out, str_dll, "refuse_str_no_coll", str_oracle, ("StringBasicAndTryGetRef",))
    run_refusal(hosts, no_core, out, str_dll, "refuse_str_no_core", str_oracle, ("StringBasicAndTryGetRef",))
    run_refusal(hosts, [], out, str_dll, "refuse_str_bare", str_oracle, ("StringBasicAndTryGetRef",))

    # Tampered System.Collections.dll (flip byte in HashSet`1 export name -> breaks forwarding)
    bad_coll = tamper_copy(runtime / "System.Collections.dll", out / "Tampered.Collections.dll",
                           lambda b: b.__setitem__(b.index(b"HashSet`1") + 4, ord("X")))
    run_refusal(hosts, [runtime / "System.Runtime.dll", bad_coll, runtime / "System.Private.CoreLib.dll"],
                out, int_dll, "refuse_tampered_collections", int_oracle, ("AddRemoveCollisionsAndFreeList",))

    # Tampered System.Private.CoreLib.dll (flip byte in HashSet`1::_buckets field name)
    bad_core = tamper_copy(runtime / "System.Private.CoreLib.dll", out / "Tampered.CoreLib.dll",
                           lambda b: b.__setitem__(b.index(b"_fastModMultiplier") + 4, ord("Z")))
    run_refusal(hosts, [runtime / "System.Runtime.dll", runtime / "System.Collections.dll", bad_core],
                out, int_dll, "refuse_tampered_corelib", int_oracle, ("AddRemoveCollisionsAndFreeList",))
    print("PASS all 6 refusal profiles (status=5, 0 trace/managed rows)", flush=True)

    # 5. Same-context recovery: refused HashSet<string> (missing System.Collections) followed by working HashSet<int>
    run_mixed_recovery(hosts, no_coll, out, rec_dll, "recovery_no_coll", rec_oracle)
    run_mixed_recovery(hosts, [], out, rec_dll, "recovery_bare", rec_oracle)
    print("PASS same-context recovery after refusal (no_coll + bare)", flush=True)
    print("ALL HASHSET LINKED AUDIT CHECKS PASSED", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.baseline.resolve() if args.baseline else None)
