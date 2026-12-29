"""Audit Enumerable set & sequence combinators on int & string via original .NET 10.0.14 IL."""
import argparse
from collections import Counter
from pathlib import Path
import sys

ROOT_DIR = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT_DIR / "tools/compat/bcl_audit"))

from linked_events import parse_events
from hash_set_linked import VIRTUAL_CALLS
from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


TRACKED_CLASSES = r"""
// Separate frames make the collected objects independent of JIT local
// liveness. The only surviving external handles are weak observations.
sealed class SequenceObserver
{
    public WeakReference wr1, wr2, wr3;

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    private string Observe(string prefix, int x, int index)
    {
        string item = string.Concat(prefix, x.ToString());
        var weak = new WeakReference(item);
        if (index == 1) wr1 = weak;
        else if (index == 2) wr2 = weak;
        else wr3 = weak;
        return item;
    }

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    public int Enumerate(int x)
    {
        var q = new string[] { Observe("gc_live_a_", x, 1) }
            .Concat(new string[] { "mid" })
            .Concat(new string[] { Observe("gc_live_b_", x, 2) })
            .Append(Observe("gc_live_c_", x, 3)).Prepend("start").Distinct();
        GC.Collect();
        int rootedBefore = (wr1.IsAlive ? 1 : 0) + (wr2.IsAlive ? 2 : 0) + (wr3.IsAlive ? 4 : 0);
        int seen = 0;
        using (var e = q.GetEnumerator())
        {
            while (e.MoveNext())
            {
                GC.Collect();
                if (e.Current != null && e.Current.StartsWith("gc_live_")) ++seen;
            }
        }
        return rootedBefore * 100 + seen * 10;
    }
}

sealed class TrackedIntSeq : IEnumerable<int>, IEnumerator<int>, IDisposable
{
    private readonly int[] _items;
    private readonly int _throwAt;
    private readonly int[] _log;
    private readonly int _id;
    private int _idx = -1;
    public int Opens, Moves, Disposes;

    public TrackedIntSeq(int[] items, int throwAt, int[] log, int id)
    {
        _items = items;
        _throwAt = throwAt;
        _log = log;
        _id = id;
    }

    private void Record(int ev)
    {
        int n = _log[0];
        if (n + 1 < _log.Length)
        {
            _log[0] = n + 1;
            _log[n + 1] = _id * 100 + ev;
        }
    }

    public IEnumerator<int> GetEnumerator()
    {
        ++Opens;
        Record(1);
        _idx = -1;
        return this;
    }

    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();

    public bool MoveNext()
    {
        ++Moves;
        int next = _idx + 1;
        Record(10 + next);
        if (_throwAt >= 0 && next == _throwAt)
            throw new FormatException("int-move-fault");
        if (next >= _items.Length) return false;
        _idx = next;
        return true;
    }

    public int Current => _items[_idx];
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();

    public void Dispose()
    {
        ++Disposes;
        Record(99);
    }
}

sealed class TrackedStringSeq : IEnumerable<string>, IEnumerator<string>, IDisposable
{
    private readonly string[] _items;
    private readonly int _throwAt;
    private readonly int[] _log;
    private readonly int _id;
    private int _idx = -1;
    public int Opens, Moves, Disposes;

    public TrackedStringSeq(string[] items, int throwAt, int[] log, int id)
    {
        _items = items;
        _throwAt = throwAt;
        _log = log;
        _id = id;
    }

    private void Record(int ev)
    {
        int n = _log[0];
        if (n + 1 < _log.Length)
        {
            _log[0] = n + 1;
            _log[n + 1] = _id * 100 + ev;
        }
    }

    public IEnumerator<string> GetEnumerator()
    {
        ++Opens;
        Record(1);
        _idx = -1;
        return this;
    }

    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();

    public bool MoveNext()
    {
        ++Moves;
        int next = _idx + 1;
        Record(10 + next);
        if (_throwAt >= 0 && next == _throwAt)
            throw new FormatException("str-move-fault");
        if (next >= _items.Length) return false;
        _idx = next;
        return true;
    }

    public string Current => _items[_idx];
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();

    public void Dispose()
    {
        ++Disposes;
        Record(99);
    }
}
"""

HELPERS = r"""
    private static int HashInts(int[] arr)
    {
        int h = arr.Length;
        for (int i = 0; i < arr.Length; ++i)
            h = unchecked(h * 31 + arr[i]);
        return h;
    }

    private static int HashStrings(string[] arr)
    {
        int h = arr.Length;
        for (int i = 0; i < arr.Length; ++i)
        {
            string s = arr[i];
            if (s == null) h = unchecked(h * 131 + 777);
            else
            {
                h = unchecked(h * 131 + s.Length * 17);
                for (int j = 0; j < s.Length; ++j)
                    h = unchecked(h * 33 + s[j]);
            }
        }
        return h;
    }

    private static int HashLog(int[] log)
    {
        int n = log[0];
        int h = n;
        for (int i = 1; i <= n; ++i)
            h = unchecked(h * 37 + log[i]);
        return h;
    }
"""


def main_source():
    methods = {
        # 1. Int set combinators: Distinct, Union (2-way & chained N-way), Intersect, Except, duplicates & empty
        "IntSetOps": """
        int k = x & 7;
        var a = new int[] { 5, k, 2, 5, 3, k, 9 };
        var b = new int[] { 3, 9, 9, 11, k };
        var c = new int[] { 11, 42, 2, 99 };
        var d = a.Distinct().ToArray();
        var u2 = a.Union(b).ToArray();
        var u3 = a.Union(b).Union(c).ToArray();
        var inter = a.Intersect(b).ToArray();
        var exc = a.Except(b).ToArray();
        var emp = Array.Empty<int>().Union(Array.Empty<int>()).Distinct().Intersect(a).Except(b).ToArray();
        return unchecked(HashInts(d) * 3 + HashInts(u2) * 5 + HashInts(u3) * 7 +
                         HashInts(inter) * 11 + HashInts(exc) * 13 + emp.Length * 17);""",

        # 2. Int Concat (2-way, 4-way ConcatNIterator, empty fast-path) + Append/Prepend (1 & chained N)
        "IntConcatAppendPrepend": """
        int k = x & 15;
        var a = new int[] { 1, 2 };
        var b = new List<int> { 2, 3 };
        var c = new int[] { 4 };
        var d = new int[] { 5, k };
        var empty = Array.Empty<int>();
        var cat2 = a.Concat(b).ToArray();
        var cat4 = a.Concat(empty).Concat(b).Concat(c).Concat(d).ToArray();
        var ap1 = a.Append(99).ToArray();
        var pp1 = a.Prepend(-99).ToArray();
        var mixed = a.Prepend(0).Append(10).Prepend(-1).Append(20).Prepend(-2).ToArray();
        int f = a.Prepend(-7).Append(8).First();
        int l = a.Prepend(-7).Append(8).Last();
        int s = empty.Append(k + 50).Single();
        int cnt = mixed.Length;
        var q = a.Concat(b).Concat(c).Prepend(0).Append(6);
        int iterHash = 0;
        foreach (int v in q) iterHash = unchecked(iterHash * 31 + v);
        return unchecked(HashInts(cat2) + HashInts(cat4) * 3 + HashInts(ap1) * 5 +
                         HashInts(pp1) * 7 + HashInts(mixed) * 11 + f * 13 + l * 17 +
                         s * 19 + cnt * 23 + iterHash * 29);""",

        # 3. Int Zip (2-arg ValueTuple & 3-arg Func) with unequal lengths & empty
        "IntZipAll": """
        int k = x & 31;
        var a = new int[] { 1, 2, 3, 4 };
        var b = new int[] { 10, 20 };
        var c = new int[] { 100, 200, 300, 400, 500 };
        var zf1 = a.Zip(b, (l, r) => unchecked(l * 100 + r + k)).ToArray();
        var zf2 = b.Zip(c, (l, r) => unchecked(l + r)).ToArray();
        var zfEmpty = a.Zip(Array.Empty<int>(), (l, r) => l + r).ToArray();
        int zt1 = 0, zt2 = 0, ztCnt = 0;
        foreach (var p in a.Zip(b)) { zt1 = unchecked(zt1 * 37 + p.First * 10 + p.Second); ++ztCnt; }
        foreach (var p in b.Zip(c)) { zt2 = unchecked(zt2 * 41 + p.First + p.Second * 3); }
        int ztCount = a.Zip(b).Count();
        int ztAny = a.Zip(Array.Empty<int>()).Any() ? 1 : 0;
        var ztFirst = a.Zip(c).First();
        var ztLast = b.Zip(a).Last();
        return unchecked(HashInts(zf1) + HashInts(zf2) * 3 + zfEmpty.Length * 5 +
                         zt1 * 7 + zt2 * 11 + ztCnt * 13 + ztCount * 17 + ztAny * 19 +
                         ztFirst.First * 23 + ztFirst.Second * 29 + ztLast.First * 31 + ztLast.Second * 37);""",

        # 4. Deferred Where/Select pipelines feeding into int combinators
        "IntDeferredPipelines": """
        int k = x & 7;
        var a = new int[] { 1, 2, 3, 4, 5, 6 };
        var b = new int[] { 4, 5, 6, 7, 8 };
        int calls = 0;
        var wa = a.Where(n => { ++calls; return n >= 2; }).Select(n => n + k);
        var wb = b.Where(n => { ++calls; return (n & 1) == 0; }).Select(n => n + k);
        var q = wa.Union(wb).Distinct().Except(new int[] { 4 + k }).Append(100).Prepend(-100);
        if (calls != 0) return -999; // Must be deferred!
        var arr = q.ToArray();
        return unchecked(HashInts(arr) * 13 + calls * 100);""",

        # 5. TrackedIntSeq: deferred evaluation order, early-exit break Dispose order, and exception unwind Dispose order
        "IntTrackedOrderAndDispose": """
        int k = x & 3;
        var log = new int[64];
        var s1 = new TrackedIntSeq(new int[] { 1, 2, 3 }, -1, log, 1);
        var s2 = new TrackedIntSeq(new int[] { 3, 4, 5 }, -1, log, 2);
        var u = s1.Union(s2);
        if (s1.Opens != 0 || s2.Opens != 0) return -901;
        int acc = 0;
        foreach (int v in u)
        {
            acc = unchecked(acc * 17 + v);
            if (v == 3) break;
        }
        int afterBreak = HashLog(log);
        // Zip early exit must Dispose both inner enumerators in exact LIFO order (e2 then e1)
        var zlog = new int[64];
        var z1 = new TrackedIntSeq(new int[] { 10, 20, 30 }, -1, zlog, 3);
        var z2 = new TrackedIntSeq(new int[] { 1, 2, 3 }, -1, zlog, 4);
        foreach (var p in z1.Zip(z2))
        {
            acc = unchecked(acc + p.First + p.Second);
            if (p.Second == 2) break;
        }
        // Zip selector throw unwinds and disposes both enumerators
        var f1 = new TrackedIntSeq(new int[] { 5, 6, 7 }, -1, zlog, 5);
        var f2 = new TrackedIntSeq(new int[] { 8, 9, 10 }, -1, zlog, 6);
        int caught = 0;
        try
        {
            foreach (int v in f1.Zip(f2, (l, r) => { if (l == 6) throw new InvalidOperationException("sel"); return l + r; }))
                acc += v;
        }
        catch (InvalidOperationException) { caught += 1; }
        // Except MoveNext fault unwinds cleanly
        var e1 = new TrackedIntSeq(new int[] { 1, 2, 3 }, 1, zlog, 7);
        var e2 = new TrackedIntSeq(new int[] { 9 }, -1, zlog, 8);
        try { e1.Except(e2).ToArray(); } catch (FormatException) { caught += 10; }
        // Intersect MoveNext fault on second sequence unwinds cleanly
        var i1 = new TrackedIntSeq(new int[] { 1, 2 }, -1, zlog, 9);
        var i2 = new TrackedIntSeq(new int[] { 2, 3 }, 1, zlog, 10);
        try { i1.Intersect(i2).ToArray(); } catch (FormatException) { caught += 100; }
        // Concat / Append / Prepend MoveNext fault unwinds cleanly
        var c1 = new TrackedIntSeq(new int[] { 1, 2 }, 1, zlog, 11);
        var c2 = new TrackedIntSeq(new int[] { 3 }, -1, zlog, 12);
        try { c1.Concat(c2).Append(4).Prepend(0).ToArray(); } catch (FormatException) { caught += 1000; }
        return unchecked(acc + afterBreak * 3 + HashLog(zlog) * 7 + caught * 13 +
                         s1.Disposes * 101 + s2.Disposes * 103 + z1.Disposes * 107 + z2.Disposes * 109 +
                         f1.Disposes * 113 + f2.Disposes * 127 + e1.Disposes * 131 + e2.Disposes * 137 +
                         i1.Disposes * 139 + i2.Disposes * 149 + c1.Disposes * 151 + k);""",

        # 6. String set combinators (default, Ordinal, OrdinalIgnoreCase, nulls, empty, chained Union equal/diff comparers)
        "StringSetOpsAndComparers": """
        string tag = (x & 1) == 0 ? "Beta" : "beta";
        var a = new string[] { "Alpha", tag, null, "alpha", "Gamma", null, "Beta" };
        // Bind the LINQ call before List<T> so the missing-dependency cases
        // exercise the set operator itself rather than the list constructor.
        var dDef = a.Distinct().ToArray();
        var b = new List<string> { "BETA", null, "Delta", "gamma" };
        var c = new string[] { "delta", "Epsilon", "ALPHA" };
        var dOrd = a.Distinct(StringComparer.Ordinal).ToArray();
        var dCI = a.Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
        var uDef = a.Union(b).ToArray();
        var uCI2 = a.Union(b, StringComparer.OrdinalIgnoreCase).ToArray();
        var uCI3 = a.Union(b, StringComparer.OrdinalIgnoreCase).Union(c, StringComparer.OrdinalIgnoreCase).ToArray();
        var uDiffCmp = a.Union(b, StringComparer.Ordinal).Union(c, StringComparer.OrdinalIgnoreCase).ToArray();
        var iDef = a.Intersect(b).ToArray();
        var iCI = a.Intersect(b, StringComparer.OrdinalIgnoreCase).ToArray();
        var eDef = a.Except(b).ToArray();
        var eCI = a.Except(b, StringComparer.OrdinalIgnoreCase).ToArray();
        var emp = Enumerable.Empty<string>().Distinct().Union(Enumerable.Empty<string>()).ToArray();
        return unchecked(HashStrings(dDef) + HashStrings(dOrd) * 3 + HashStrings(dCI) * 5 +
                         HashStrings(uDef) * 7 + HashStrings(uCI2) * 11 + HashStrings(uCI3) * 13 +
                         HashStrings(uDiffCmp) * 17 + HashStrings(iDef) * 19 + HashStrings(iCI) * 23 +
                         HashStrings(eDef) * 29 + HashStrings(eCI) * 31 + emp.Length * 37);""",

        # 7. String Concat, Append, Prepend (1 & chained N, nulls, First/Last/Single/Count/Any/TryGetNonEnumeratedCount)
        "StringConcatAppendPrepend": """
        string s0 = (x & 1) == 0 ? "e" : "o";
        var a = new string[] { "a", null };
        var b = new List<string> { "b", "c" };
        var c = new string[] { s0 };
        var d = new string[] { "d" };
        var cat2 = a.Concat(b).ToArray();
        var cat4 = a.Concat(Enumerable.Empty<string>()).Concat(b).Concat(c).Concat(d).ToArray();
        var ap1 = a.Append("tail").ToArray();
        var pp1 = a.Prepend(null).ToArray();
        var mixed = a.Prepend("p1").Append("a1").Prepend("p2").Append(null).Prepend("p3").ToArray();
        var q = a.Concat(b).Concat(c).Prepend("head").Append("end");
        string first = q.First();
        string last = q.Last();
        string single = Enumerable.Empty<string>().Append(s0).Single();
        string defFirst = Enumerable.Empty<string>().FirstOrDefault("fallback");
        string defSingle = Enumerable.Empty<string>().SingleOrDefault("defS");
        int ncnt = 0;
        int gotCount = a.Concat(b).TryGetNonEnumeratedCount(out ncnt) ? ncnt : -1;
        int anyEmpty = Enumerable.Empty<string>().Any() ? 1 : 0;
        int anyNonEmpty = q.Any() ? 1 : 0;
        int errMask = 0;
        try { Enumerable.Empty<string>().First(); } catch (InvalidOperationException ex) { if (ex.Message.Length > 0) errMask |= 1; }
        try { Enumerable.Empty<string>().Last(); } catch (InvalidOperationException ex) { if (ex.Message.Length > 0) errMask |= 2; }
        try { Enumerable.Empty<string>().Single(); } catch (InvalidOperationException ex) { if (ex.Message.Length > 0) errMask |= 4; }
        try { a.Single(); } catch (InvalidOperationException ex) { if (ex.Message.Length > 0) errMask |= 8; }
        return unchecked(HashStrings(cat2) + HashStrings(cat4) * 3 + HashStrings(ap1) * 5 +
                         HashStrings(pp1) * 7 + HashStrings(mixed) * 11 +
                         (first == "head" ? 13 : 0) + (last == "end" ? 17 : 0) +
                         (single == s0 ? 19 : 0) + (defFirst == "fallback" ? 23 : 0) +
                         (defSingle == "defS" ? 29 : 0) + gotCount * 31 + anyEmpty * 37 +
                         anyNonEmpty * 41 + errMask * 43);""",

        # 8. String & Mixed (int, string) / (string, int) / (string, string) Zip (2-arg ValueTuple & 3-arg Func)
        "StringAndMixedZip": """
        int k = x & 7;
        var nums = new int[] { 10, 20, 30, 40 };
        var strs = new string[] { "aa", null, "ccc" };
        var strs2 = new string[] { "X", "YY" };
        var zss = strs.Zip(strs2, (l, r) => (l ?? "N") + ":" + r).ToArray();
        var zis = nums.Zip(strs, (n, s) => n.ToString() + "/" + (s ?? "-")).ToArray();
        var zsi = strs.Zip(nums, (s, n) => (s == null ? -1 : s.Length) * 100 + n + k).ToArray();
        int hSS = 0, hIS = 0, hSI = 0;
        foreach (var p in strs.Zip(strs2))
            hSS = unchecked(hSS * 31 + (p.First == null ? 7 : p.First.Length) * 10 + p.Second.Length);
        foreach (var p in nums.Zip(strs))
            hIS = unchecked(hIS * 37 + p.First + (p.Second == null ? 3 : p.Second.Length));
        foreach (var p in strs.Zip(nums))
            hSI = unchecked(hSI * 41 + (p.First == null ? 5 : p.First.Length) * 100 + p.Second);
        var pFirst = nums.Zip(strs).First();
        var pLast = strs.Zip(strs2).Last();
        int pCount = strs.Zip(nums).Count();
        return unchecked(HashStrings(zss) + HashStrings(zis) * 3 + HashInts(zsi) * 5 +
                         hSS * 7 + hIS * 11 + hSI * 13 + pFirst.First * 17 +
                         (pFirst.Second == "aa" ? 19 : 0) + (pLast.Second == "YY" ? 23 : 0) + pCount * 29);""",

        # 9. TrackedStringSeq: deferred order, early-exit break Dispose, exception unwind Dispose
        "StringTrackedOrderAndDispose": """
        var log = new int[64];
        var s1 = new TrackedStringSeq(new string[] { "a", "b", "c" }, -1, log, 1);
        var s2 = new TrackedStringSeq(new string[] { "b", "d" }, -1, log, 2);
        var q = s1.Union(s2, StringComparer.OrdinalIgnoreCase);
        if (s1.Opens != 0 || s2.Opens != 0) return -801;
        int acc = 0;
        foreach (string v in q)
        {
            acc = unchecked(acc * 31 + v[0]);
            if (v == "c") break;
        }
        var z1 = new TrackedStringSeq(new string[] { "p", "q", "r" }, -1, log, 3);
        var z2 = new TrackedStringSeq(new string[] { "x", "y" }, -1, log, 4);
        int caught = 0;
        try
        {
            foreach (string s in z1.Zip(z2, (a, b) => { if (a == "q") throw new FormatException("szip"); return a + b; }))
                acc += s.Length;
        }
        catch (FormatException) { caught += 1; }
        var e1 = new TrackedStringSeq(new string[] { "m", "n" }, 1, log, 5);
        var e2 = new TrackedStringSeq(new string[] { "k" }, -1, log, 6);
        try { e1.Except(e2).ToArray(); } catch (FormatException) { caught += 10; }
        return unchecked(acc + HashLog(log) * 7 + caught * 13 +
                         s1.Disposes * 101 + s2.Disposes * 103 + z1.Disposes * 107 +
                         z2.Disposes * 109 + e1.Disposes * 113 + e2.Disposes * 127 + (x & 1));""",

        # 10. ArgumentNullException exact ParamName & Message across all 8 combinators (int & string) + recovery
        "NullArgumentParamNames": """
        IEnumerable<int> nilI = null;
        IEnumerable<string> nilS = null;
        var aI = new int[] { 1, 2 };
        var aS = new string[] { "a" };
        int bits = 0;
        try { nilI.Distinct(); } catch (ArgumentNullException e) { if (e.ParamName == "source" && e.Message.Length > 0) bits |= 1 << 0; }
        try { nilI.Union(aI); } catch (ArgumentNullException e) { if (e.ParamName == "first") bits |= 1 << 1; }
        try { aI.Union(nilI); } catch (ArgumentNullException e) { if (e.ParamName == "second") bits |= 1 << 2; }
        try { nilI.Intersect(aI); } catch (ArgumentNullException e) { if (e.ParamName == "first") bits |= 1 << 3; }
        try { aI.Intersect(nilI); } catch (ArgumentNullException e) { if (e.ParamName == "second") bits |= 1 << 4; }
        try { nilI.Except(aI); } catch (ArgumentNullException e) { if (e.ParamName == "first") bits |= 1 << 5; }
        try { aI.Except(nilI); } catch (ArgumentNullException e) { if (e.ParamName == "second") bits |= 1 << 6; }
        try { nilI.Concat(aI); } catch (ArgumentNullException e) { if (e.ParamName == "first") bits |= 1 << 7; }
        try { aI.Concat(nilI); } catch (ArgumentNullException e) { if (e.ParamName == "second") bits |= 1 << 8; }
        try { nilI.Append(1); } catch (ArgumentNullException e) { if (e.ParamName == "source") bits |= 1 << 9; }
        try { nilI.Prepend(1); } catch (ArgumentNullException e) { if (e.ParamName == "source") bits |= 1 << 10; }
        try { nilI.Zip(aI); } catch (ArgumentNullException e) { if (e.ParamName == "first") bits |= 1 << 11; }
        try { aI.Zip(nilI); } catch (ArgumentNullException e) { if (e.ParamName == "second") bits |= 1 << 12; }
        try { aI.Zip(aI, (Func<int, int, int>)null); } catch (ArgumentNullException e) { if (e.ParamName == "resultSelector") bits |= 1 << 13; }
        try { nilS.Distinct(StringComparer.Ordinal); } catch (ArgumentNullException e) { if (e.ParamName == "source") bits |= 1 << 14; }
        try { aS.Union(nilS, StringComparer.OrdinalIgnoreCase); } catch (ArgumentNullException e) { if (e.ParamName == "second") bits |= 1 << 15; }
        try { nilS.Append("x"); } catch (ArgumentNullException e) { if (e.ParamName == "source") bits |= 1 << 16; }
        try { aS.Zip(aS, (Func<string, string, string>)null); } catch (ArgumentNullException e) { if (e.ParamName == "resultSelector") bits |= 1 << 17; }
        // In-method recovery after all 18 ArgumentNullException throws:
        var ok = aS.Append("b").Distinct().ToArray();
        return bits + ok.Length * 1000000 + (x & 0);""",

        # 11. GC rooting across GC.Collect() inside HashSet<string>, SingleLinkedNode<string>, ConcatNIterator & active enumerator
        "GcRootingAndReclamation": """
        var owner = new SequenceObserver();
        int mark = owner.Enumerate(x);
        GC.Collect();
        // Verify strict reclamation after iterator & sequence references are dropped.
        int reclaimed = (!owner.wr1.IsAlive ? 1 : 0) + (!owner.wr2.IsAlive ? 2 : 0) + (!owner.wr3.IsAlive ? 4 : 0);
        return mark + reclaimed;""",
    }
    code, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    # Inject helpers inside SumCases class and Tracked classes after it
    marker = "    public static int IntSetOps(int x)"
    code = code.replace(marker, HELPERS + "\n" + marker)
    return "using System.Collections;\nusing System.Collections.Generic;\n" + code + TRACKED_CLASSES, names


def bare_int_source():
    """Standalone int combinators that must continue to pass without --load System.Linq.dll."""
    methods = {
        "BareIntCombinators": """
        var a = new int[] { 1, 2, 2, 3, 4 };
        var b = new int[] { 3, 4, 5 };
        var d = a.Distinct().ToArray();
        var u = a.Union(b).ToArray();
        var i = a.Intersect(b).ToArray();
        var e = a.Except(b).ToArray();
        var c = a.Concat(b).Append(9).Prepend(0).ToArray();
        var z = a.Zip(b, (l, r) => l * 10 + r).ToArray();
        return d.Length * 100000 + u.Length * 10000 + i.Length * 1000 +
               e.Length * 100 + c.Length * 10 + z.Length + (x & 1);""",
    }
    return caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})


def check_audit(data, dispatch, managed, dll_sha):
    # 1. Zero legacy 1002F rows on migrated setops combinators!
    legacy = [r for r in dispatch if r[2] == "1002F"]
    require(len(legacy) == 0, f"unexpected legacy 1002F rows: {legacy[:5]}")

    # 2. Strict linked_events.parse_events validation (0 violations!)
    roots = list(parse_events(managed, virtual_calls=VIRTUAL_CALLS))
    require(len(roots) > 0, "no managed LINQ events recorded")
    ev_counts = Counter(r[-1] for r in managed)
    entered_linq = set(r[7] for r in managed if r[-1] == "enter" and r[5] == LINQ)
    entered_core = set(r[7] for r in managed if r[-1] == "enter" and r[5] == CORE)

    # 3. Verify original .NET 10.0.14 System.Linq.dll combinators, iterators & state machines executed!
    required_linq = (
        "System.Linq.Enumerable::Distinct",
        "System.Linq.Enumerable::Union",
        "System.Linq.Enumerable::Intersect",
        "System.Linq.Enumerable::Except",
        "System.Linq.Enumerable::Concat",
        "System.Linq.Enumerable::Append",
        "System.Linq.Enumerable::Prepend",
        "System.Linq.Enumerable::Zip",
        "System.Linq.Enumerable+Concat2Iterator`1::Concat",
        "System.Linq.Enumerable+ConcatNIterator`1::ToArray",
        "System.Linq.Enumerable+AppendPrepend1Iterator`1::Append",
        "System.Linq.Enumerable+AppendPrependN`1::ToArray",
        "System.Linq.Enumerable+DistinctIterator`1::ToArray",
        "System.Linq.Enumerable+UnionIterator2`1::Union",
        # MoveNext belongs to the base class. The N-way iterator supplies
        # GetEnumerable through its virtual slot in .NET 10.0.14.
        "System.Linq.Enumerable+UnionIterator`1::MoveNext",
        "System.Linq.Enumerable+UnionIteratorN`1::GetEnumerable",
        "System.Linq.Enumerable+<ExceptIterator>d__88`1::MoveNext",
        "System.Linq.Enumerable+<IntersectIterator>d__121`1::MoveNext",
        "System.Linq.Enumerable+<ZipIterator>d__361`2::MoveNext",
        "System.Linq.Enumerable+<ZipIterator>d__362`3::MoveNext",
        "System.Linq.ThrowHelper::ThrowArgumentNullException",
        "System.Linq.Utilities::AreEqualityComparersEqual",
    )
    missing_linq = [m for m in required_linq if m not in entered_linq]
    require(not missing_linq, f"missing System.Linq.dll IL methods: {missing_linq}")

    entered = {(r[6], r[7]) for r in managed if r[-1] == "enter" and r[5] == LINQ}
    require(("06000357", "System.Linq.Enumerable+UnionIterator`1::MoveNext") in entered and
            ("06000364", "System.Linq.Enumerable+UnionIteratorN`1::GetEnumerable") in entered,
            "missing union base or derived iterator IL")
    require(any(r[-1] == "callback" and r[5] == dll_sha and r[0].endswith("::IntDeferredPipelines")
                for r in managed), "missing deferred selector callback")

    # 4. Verify original .NET 10.0.14 System.Private.CoreLib.dll HashSet<T> / HashHelpers / String hashing IL executed!
    required_core = (
        "System.Collections.Generic.HashSet`1::AddIfNotPresent",
        "System.Collections.Generic.HashSet`1::Remove",
        "System.Collections.Generic.HashSet`1::UnionWith",
        "System.Collections.Generic.HashSet`1::Initialize",
        "System.Collections.HashHelpers::GetPrime",
        "System.Collections.Generic.NonRandomizedStringEqualityComparer::GetStringComparer",
        "System.String::GetNonRandomizedHashCode",
    )
    missing_core = [m for m in required_core if m not in entered_core]
    require(not missing_core, f"missing CoreLib IL methods: {missing_core}")

    # 5. Verify user callbacks recorded (TrackedIntSeq/TrackedStringSeq MoveNext/Dispose)
    require(ev_counts.get("callback", 0) > 0, "expected user callback events")
    require(ev_counts.get("callback-unwind", 0) > 0, "expected user callback-unwind events")
    return {
        "roots": len(roots),
        "events": len(managed),
        "linq_methods": len(entered_linq),
        "core_methods": len(entered_core),
        "counts": dict(ev_counts),
    }


def check(out, fx, hosts):
    images = dependencies(fx)
    out.mkdir(parents=True, exist_ok=True)

    # A. Main comprehensive suite (int + string + mixed Zip + tracked Dispose + GC rooting + null ParamNames)
    dll, names = compile_cases(out / "main", main_source, "LinqSetOpsLinked")
    reference = oracle(out / "main", "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    gc_ref = data.pop("GcRootingAndReclamation")
    require(list(gc_ref) == [737] * len(INPUTS), f"Unexpected reference GC result {gc_ref}")
    res, paths = hosts_run(out / "main/loaded", hosts, dll, images, data)
    verify_host(res, data)
    dispatch, managed = map(read_rows, paths)
    stats = check_audit(data, dispatch, managed, digest(dll))
    print("PASS main suite (10 oracle-matched methods x5=50 rows):", stats, flush=True)

    # Run GcRootingAndReclamation on both hosts and verify rootedBefore==7, seen==3, reclaimed==7 -> 737!
    gc_data = {"GcRootingAndReclamation": [737] * len(INPUTS)}
    gc_res, gc_paths = hosts_run(out / "main/gc", hosts, dll, images, gc_data)
    verify_host(gc_res, gc_data)
    gc_disp, gc_man = map(read_rows, gc_paths)
    require(len(list(parse_events(gc_man, virtual_calls=VIRTUAL_CALLS))) > 0 and not any(r[2] == "1002F" for r in gc_disp),
            "GcRootingAndReclamation audit failed")
    print(f"PASS GcRootingAndReclamation (rooted=7 seen=3 reclaimed=7 -> 737, dotnet_jit_ref={gc_ref[0]})", flush=True)

    # B. Forward vs reverse dependency load order must produce byte-identical traces!
    sample = {k: data[k] for k in ("IntSetOps", "StringSetOpsAndComparers", "StringAndMixedZip")}
    f_res, f_paths = hosts_run(out / "order/fwd", hosts, dll, images, sample)
    verify_host(f_res, sample)
    r_res, r_paths = hosts_run(out / "order/rev", hosts, dll, list(reversed(images)), sample)
    verify_host(r_res, sample)
    require(f_paths[0].read_bytes() == r_paths[0].read_bytes() and
            f_paths[1].read_bytes() == r_paths[1].read_bytes(),
            "reversed dependency load order changed trace")
    print("PASS forward == reverse --load order (byte-identical dispatch + managed traces)", flush=True)

    # C. Bare-load int combinators (WITHOUT System.Linq.dll) remain intact!
    bare_dll, bare_names = compile_cases(out / "bare", bare_int_source, "BareIntLinq")
    bare_ref = oracle(out / "bare", "reference", bare_dll, bare_names, fx / "System.Linq.dll")
    bare_data = {k: v for k, v in bare_ref.items() if k not in PROBES}
    b_res, b_paths = hosts_run(out / "bare/run", hosts, bare_dll, [], bare_data)
    verify_host(b_res, bare_data)
    b_disp, b_man = map(read_rows, b_paths)
    require(not any(r[5] == LINQ for r in b_man) and any(r[2] == "1002F" for r in b_disp),
            "bare-load int combinators did not stay on legacy control path")
    print("PASS bare-load int combinators (no System.Linq.dll, legacy control preserved)", flush=True)

    # D. Refusal matrix (status=5, 0 trace/managed rows):
    str_sample = {"StringSetOpsAndComparers": data["StringSetOpsAndComparers"],
                  "StringAndMixedZip": data["StringAndMixedZip"]}
    # D1. Missing System.Linq.dll for string/tuple combinators
    no_linq = [p for p in images if p.name != "System.Linq.dll"]
    nl_res, nl_paths = hosts_run(out / "refusal/no-linq", hosts, dll, no_linq, str_sample)
    verify_host(nl_res, str_sample, str_sample, 5,
                "System.Linq.dll is required for linked LINQ set operations")
    require(not any(map(read_rows, nl_paths)), "executed string/tuple combinators without System.Linq.dll")
    # D2. Missing System.Private.CoreLib.dll
    no_core = [p for p in images if p.name != "System.Private.CoreLib.dll"]
    nc_res, nc_paths = hosts_run(out / "refusal/no-core", hosts, dll, no_core, sample)
    verify_host(nc_res, sample, sample, 5)
    require(not any(map(read_rows, nc_paths)), "executed without CoreLib")
    # D3. Missing System.Runtime.dll
    no_rt = [p for p in images if p.name != "System.Runtime.dll"]
    nr_res, nr_paths = hosts_run(out / "refusal/no-runtime", hosts, dll, no_rt, sample)
    verify_host(nr_res, sample, sample, 5)
    require(not any(map(read_rows, nr_paths)), "executed without System.Runtime")
    # D4. Tampered System.Linq.dll (1-byte flip)
    tdir = out / "refusal/tampered-linq"
    tdir.mkdir(parents=True, exist_ok=True)
    bad_linq = tdir / "System.Linq.dll"
    raw = bytearray((fx / "System.Linq.dll").read_bytes())
    raw[-1] ^= 0xFF
    bad_linq.write_bytes(raw)
    t_imgs = [bad_linq if p.name == "System.Linq.dll" else p for p in images]
    tl_res, tl_paths = hosts_run(tdir / "run", hosts, dll, t_imgs, sample)
    digest_error = "unapproved .NET 10.0.14 assembly digest for linked LINQ"
    verify_host(tl_res, sample, sample, 5, digest_error)
    require(not any(map(read_rows, tl_paths)), "executed tampered System.Linq.dll")
    # D5. Tampered System.Private.CoreLib.dll (1-byte flip)
    cdir = out / "refusal/tampered-core"
    cdir.mkdir(parents=True, exist_ok=True)
    bad_core = cdir / "System.Private.CoreLib.dll"
    craw = bytearray((fx / "System.Private.CoreLib.dll").read_bytes())
    craw[-1] ^= 0xFF
    bad_core.write_bytes(craw)
    c_imgs = [bad_core if p.name == "System.Private.CoreLib.dll" else p for p in images]
    tc_res, tc_paths = hosts_run(cdir / "run", hosts, dll, c_imgs, sample)
    verify_host(tc_res, sample, sample, 5, digest_error)
    require(not any(map(read_rows, tc_paths)), "executed tampered CoreLib")
    print("PASS all 5 refusal checks (no-linq, no-core, no-runtime, tampered-linq, tampered-core -> status=5, 0 rows)", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
