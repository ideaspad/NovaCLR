"""Verify original .NET 10.0.14 System.Linq.Enumerable.Contains<Int32> IL execution."""
import argparse
from collections import Counter
from pathlib import Path
import shutil
import sys

for _p in (Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit", Path.cwd() / "tools/compat/bcl_audit"):
    if _p.is_dir():
        sys.path.insert(0, str(_p))

from contextlib import closing
from joint_pe import Image
from linked_events import LinkedEvent, LinkedFrame, parse_events
from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host
from time_comparers import bindings as comparer_bindings


EXTRA_TYPES = r"""
sealed class ImplicitColl : ICollection<int>
{
    public int ContainsCalls, EnumCalls, Fault;
    readonly int _hit;
    public ImplicitColl(int hit, int fault = 0) { _hit = hit; Fault = fault; }
    public int Count => 1;
    public bool IsReadOnly => true;
    public void Add(int item) => throw new NotSupportedException();
    public void Clear() => throw new NotSupportedException();
    public bool Contains(int item)
    {
        ++ContainsCalls;
        GC.Collect();
        if (Fault == 1) throw new FormatException();
        return item == _hit;
    }
    public void CopyTo(int[] array, int arrayIndex) => throw new NotSupportedException();
    public bool Remove(int item) => throw new NotSupportedException();
    public IEnumerator<int> GetEnumerator() { ++EnumCalls; throw new InvalidOperationException(); }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
}

sealed class ExplicitColl : ICollection<int>
{
    public int ContainsCalls, EnumCalls;
    readonly int _hit;
    public ExplicitColl(int hit) => _hit = hit;
    int ICollection<int>.Count => 1;
    bool ICollection<int>.IsReadOnly => true;
    void ICollection<int>.Add(int item) => throw new NotSupportedException();
    void ICollection<int>.Clear() => throw new NotSupportedException();
    bool ICollection<int>.Contains(int item) { ++ContainsCalls; GC.Collect(); return item == _hit; }
    void ICollection<int>.CopyTo(int[] array, int arrayIndex) => throw new NotSupportedException();
    bool ICollection<int>.Remove(int item) => throw new NotSupportedException();
    IEnumerator<int> IEnumerable<int>.GetEnumerator() { ++EnumCalls; throw new InvalidOperationException(); }
    IEnumerator IEnumerable.GetEnumerator() => ((IEnumerable<int>)this).GetEnumerator();
}

sealed class UserList : IList<int>
{
    public int ContainsCalls, CountCalls, ItemCalls, EnumCalls;
    readonly int[] _items;
    public UserList(int[] items) => _items = items;
    public int Count { get { ++CountCalls; return _items.Length; } }
    public bool IsReadOnly => true;
    public int this[int index]
    {
        get { ++ItemCalls; GC.Collect(); return _items[index]; }
        set => throw new NotSupportedException();
    }
    public bool Contains(int item)
    {
        ++ContainsCalls;
        GC.Collect();
        for (int i = 0; i < _items.Length; ++i)
            if (_items[i] == item) return true;
        return false;
    }
    public int IndexOf(int item) => throw new NotSupportedException();
    public void Insert(int index, int item) => throw new NotSupportedException();
    public void RemoveAt(int index) => throw new NotSupportedException();
    public void Add(int item) => throw new NotSupportedException();
    public void Clear() => throw new NotSupportedException();
    public void CopyTo(int[] array, int arrayIndex) => throw new NotSupportedException();
    public bool Remove(int item) => throw new NotSupportedException();
    public IEnumerator<int> GetEnumerator() { ++EnumCalls; throw new InvalidOperationException(); }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
}

sealed class CombinedEnum : IEnumerable<int>, IEnumerator<int>
{
    public int Opens, Moves, Reads, Closes, Fault;
    readonly int[] _data;
    int _idx = -1;
    public CombinedEnum(int[] data, int fault = 0) { _data = data; Fault = fault; }
    public IEnumerator<int> GetEnumerator()
    {
        ++Opens;
        if (Fault == 1) return null;
        if (Fault == 5) throw new FormatException();
        return this;
    }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool MoveNext()
    {
        ++Moves;
        GC.Collect();
        if ((Fault == 2 || Fault == 6) && Moves == 2) throw new FormatException();
        return ++_idx < _data.Length;
    }
    public int Current
    {
        get
        {
            ++Reads;
            if (Fault == 3 && Reads == 2) throw new OverflowException();
            return _data[_idx];
        }
    }
    object IEnumerator.Current => Current;
    public void Dispose()
    {
        ++Closes;
        if (Fault == 4 || Fault == 6) throw new ArgumentException();
    }
    public void Reset() => throw new NotSupportedException();
}

sealed class SeparateEnum : IEnumerable<int>
{
    public int Opens, Moves, Reads, Closes;
    readonly int[] _data;
    public SeparateEnum(int[] data) => _data = data;
    public IEnumerator<int> GetEnumerator() { ++Opens; return new Cursor(this); }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    sealed class Cursor : IEnumerator<int>
    {
        readonly SeparateEnum _owner;
        int _idx = -1;
        public Cursor(SeparateEnum owner) => _owner = owner;
        public bool MoveNext() { ++_owner.Moves; GC.Collect(); return ++_idx < _owner._data.Length; }
        public int Current { get { ++_owner.Reads; return _owner._data[_idx]; } }
        object IEnumerator.Current => Current;
        public void Dispose() { ++_owner.Closes; }
        public void Reset() => throw new NotSupportedException();
    }
}
"""


def main_source():
    methods = {
        "ArrayHit": "var a = new int[] { 7, x, 17 }; return Enumerable.Contains(a, x) ? 1 : 0;",
        "ArrayMiss": "var a = new int[] { 7, 11, 17 }; int target = (x == 7 || x == 11 || x == 17) ? 99 : x; return Enumerable.Contains(a, target) ? 1 : 0;",
        "ArrayEmpty": "var a = new int[0]; return Enumerable.Contains(a, x) ? 1 : 0;",
        "ArrayLarge": """var a = new int[65];
        for (int i = 0; i < 65; ++i) a[i] = unchecked(i * 3 - 50);
        a[63] = x;
        bool h1 = Enumerable.Contains(a, x);
        bool h2 = Enumerable.Contains(a, unchecked(x ^ 0x55555555));
        return (h1 ? 10 : 0) + (h2 ? 1 : 0);""",
        "ListHit": "var l = new List<int>(3) { 7, x, 17 }; return Enumerable.Contains(l, x) ? 1 : 0;",
        "ListMiss": "var l = new List<int>(3) { 7, 11, 17 }; int target = (x == 7 || x == 11 || x == 17) ? 99 : x; return Enumerable.Contains(l, target) ? 1 : 0;",
        "ListEmpty": "var l = new List<int>(); return Enumerable.Contains(l, x) ? 1 : 0;",
        "ListStaleCapacity": """var l = new List<int>(4) { 7, x, 17 };
        l.RemoveAt(1);
        bool afterRemove = Enumerable.Contains(l, x == 7 || x == 17 ? 99 : x);
        l.Clear();
        bool afterClear = Enumerable.Contains(l, 7);
        return (afterRemove ? 1 : 0) + (afterClear ? 10 : 0);""",
        "ListWidenedIList": "IList<int> l = new List<int>(3) { 7, x, 17 }; return Enumerable.Contains(l, x) ? 1 : 0;",
        "ListWidenedIReadOnlyList": "IReadOnlyList<int> l = new List<int>(3) { 7, x, 17 }; return Enumerable.Contains(l, x) ? 1 : 0;",
        "RangeHit": "int s = x > 100 || x < -100 ? 10 : x; return Enumerable.Range(s, 5).Contains(s + 3) ? 1 : 0;",
        "RangeMiss": "int s = x > 100 || x < -100 ? 10 : x; return Enumerable.Range(s, 5).Contains(s + 5) ? 1 : 0;",
        "RangeEmpty": "return Enumerable.Range(x, 0).Contains(x) ? 1 : 0;",
        "RangeMaxBoundary": """var r = Enumerable.Range(int.MaxValue - 2, 3);
        int b = (r.Contains(int.MaxValue) ? 1 : 0) + (r.Contains(int.MaxValue - 2) ? 2 : 0) +
                (r.Contains(int.MaxValue - 3) ? 4 : 0) + (r.Contains(int.MinValue) ? 8 : 0) +
                (r.Contains(x) ? 16 : 0);
        return b;""",
        "RangeLarge": "return (Enumerable.Range(0, 5000000).Contains(4999999) ? 1 : 0) + (Enumerable.Range(0, 5000000).Contains(-1) ? 2 : 0);",
        "RepeatHit": "return Enumerable.Repeat(x, 3).Contains(x) ? 1 : 0;",
        "RepeatMiss": "return Enumerable.Repeat(x, 3).Contains(unchecked(x + 1)) ? 1 : 0;",
        "RepeatEmpty": "return Enumerable.Repeat(x, 0).Contains(x) ? 1 : 0;",
        "ArrayWhereHit": "var a = new int[] { 7, x, 17 }; int c = 0; bool ok = a.Where(v => { ++c; GC.Collect(); return c >= 2; }).Contains(x); return (ok ? 1 : 0) + c * 10;",
        "ArrayWhereMiss": "var a = new int[] { 7, 11, 17 }; int c = 0; bool ok = a.Where(v => { ++c; return v != 11; }).Contains(11); return (ok ? 1 : 0) + c * 10;",
        "ArrayWhereEmpty": "var a = new int[0]; int c = 0; bool ok = a.Where(v => { ++c; return true; }).Contains(x); return (ok ? 1 : 0) + c * 10;",
        "ArrayWhereFault": """var a = new int[] { 7, x, 17 };
        int c = 0, r = 0;
        var q = a.Where(v => { ++c; GC.Collect(); if (c == 1) throw new FormatException(); return true; });
        try { _ = q.Contains(x); return -99; } catch (FormatException) { r += 100; }
        r += q.Contains(x) ? 1 : 0;
        return r + c * 10;""",
        "ListWhereHit": "var l = new List<int>(3) { 7, x, 17 }; int c = 0; bool ok = l.Where(v => { ++c; GC.Collect(); return c >= 2; }).Contains(x); return (ok ? 1 : 0) + c * 10;",
        "ListWhereMiss": "var l = new List<int>(3) { 7, 11, 17 }; int c = 0; bool ok = l.Where(v => { ++c; return false; }).Contains(11); return (ok ? 1 : 0) + c * 10;",
        "ListWhereMutate": """var l = new List<int>(3) { 7, x, 17 };
        int c = 0, r = 0;
        try { _ = l.Where(v => { ++c; if (c == 1) l.Add(99); return false; }).Contains(99); return -98; }
        catch (InvalidOperationException) { r = 100; }
        return r + c * 10 + l.Count;""",
        "ArraySelectHit": "var a = new int[] { 1, 2, 3 }; int c = 0; bool ok = a.Select(v => { ++c; GC.Collect(); return unchecked(v + x); }).Contains(unchecked(2 + x)); return (ok ? 1 : 0) + c * 10;",
        "ArraySelectMiss": "var a = new int[] { 1, 2, 3 }; int c = 0; bool ok = a.Select(v => { ++c; return unchecked(v + x); }).Contains(unchecked(9 + x)); return (ok ? 1 : 0) + c * 10;",
        "ListSelectHit": "var l = new List<int>(3) { 1, 2, 3 }; int c = 0; bool ok = l.Select(v => { ++c; GC.Collect(); return unchecked(v + x); }).Contains(unchecked(2 + x)); return (ok ? 1 : 0) + c * 10;",
        "ListSelectMiss": "var l = new List<int>(3) { 1, 2, 3 }; int c = 0; bool ok = l.Select(v => { ++c; return unchecked(v + x); }).Contains(unchecked(9 + x)); return (ok ? 1 : 0) + c * 10;",
        "ListSelectShrink": """var l = new List<int>(3) { 1, 2, 3 };
        int c = 0, r = 0;
        try { _ = l.Select(v => { ++c; if (c == 1) l.Clear(); return v; }).Contains(99); return -97; }
        catch (ArgumentOutOfRangeException) { r = 100; }
        return r + c * 10;""",
        "ArrayWhereSelectHit": "var a = new int[] { 1, 2, 3 }; int p = 0, m = 0; bool ok = a.Where(v => { ++p; return v != 1; }).Select(v => { ++m; GC.Collect(); return unchecked(v + x); }).Contains(unchecked(2 + x)); return (ok ? 1 : 0) + p * 10 + m * 100;",
        "ArrayWhereSelectMiss": "var a = new int[] { 1, 2, 3 }; int p = 0, m = 0; bool ok = a.Where(v => { ++p; return v != 1; }).Select(v => { ++m; return unchecked(v + x); }).Contains(unchecked(9 + x)); return (ok ? 1 : 0) + p * 10 + m * 100;",
        "ListWhereSelectHit": "var l = new List<int>(3) { 1, 2, 3 }; int p = 0, m = 0; bool ok = l.Where(v => { ++p; return v != 1; }).Select(v => { ++m; GC.Collect(); return unchecked(v + x); }).Contains(unchecked(2 + x)); return (ok ? 1 : 0) + p * 10 + m * 100;",
        "ListWhereSelectMiss": "var l = new List<int>(3) { 1, 2, 3 }; int p = 0, m = 0; bool ok = l.Where(v => { ++p; return v != 1; }).Select(v => { ++m; return unchecked(v + x); }).Contains(unchecked(9 + x)); return (ok ? 1 : 0) + p * 10 + m * 100;",
        "ListWhereSelectFault": """var l = new List<int>(3) { 1, 2, 3 };
        int m = 0, r = 0;
        var q = l.Where(v => v >= 2).Select(v => { ++m; GC.Collect(); if (m == 1) throw new OverflowException(); return unchecked(v + x); });
        try { _ = q.Contains(unchecked(3 + x)); return -96; } catch (OverflowException) { r += 100; }
        r += q.Contains(unchecked(3 + x)) ? 1 : 0;
        return r + m * 10;""",
        "ChainedWhereHit": "var a = new int[] { 1, 2, 3, 4 }; return a.Where(v => v >= 2).Where(v => v != 2).Contains(3) ? 1 : 0;",
        "ChainedSelectWhereHit": "var a = new int[] { 1, 2, 3 }; return a.Select(v => unchecked(v + x)).Where(v => v != unchecked(1 + x)).Contains(unchecked(3 + x)) ? 1 : 0;",
        "ChainedWhereSelectWhereHit": "var a = new int[] { 1, 2, 3, 4 }; return a.Where(v => v >= 2).Select(v => unchecked(v * 2)).Where(v => v > 4).Contains(6) ? 1 : 0;",
        "ChainedWhereWhereSelectHit": "var a = new int[] { 1, 2, 3, 4 }; return a.Where(v => v >= 2).Where(v => v != 3).Select(v => unchecked(v + x)).Contains(unchecked(4 + x)) ? 1 : 0;",
        "ChainedSelectWhereSelectHit": "var a = new int[] { 1, 2, 3, 4 }; return a.Select(v => v + 1).Where(v => v >= 3).Select(v => unchecked(v * 2 + x)).Contains(unchecked(8 + x)) ? 1 : 0;",
        "SkipTakeArrayHit": "var a = new int[] { 1, x, 5, 9, 11 }; return a.Skip(1).Take(3).Contains(x) ? 1 : 0;",
        "SkipTakeArrayOutOfWindow": "var a = new int[] { 10, 20, 30, 40, 50 }; return (a.Skip(1).Take(2).Contains(10) ? 1 : 0) + (a.Skip(1).Take(2).Contains(40) ? 2 : 0) + (a.Skip(1).Take(2).Contains(20) ? 4 : 0);",
        "SkipTakeListHit": "var l = new List<int>(5) { 1, x, 5, 9, 11 }; return l.Skip(1).Take(3).Contains(x) ? 1 : 0;",
        "SkipTakeListEmptyWindow": "var l = new List<int>(3) { 1, x, 5 }; return l.Skip(5).Take(2).Contains(x) ? 1 : 0;",
        "SkipTakeSelectHit": "var a = new int[] { 1, 2, 3, 4 }; return a.Select(v => unchecked(v + x)).Skip(1).Take(2).Contains(unchecked(3 + x)) ? 1 : 0;",
        "SkipTakeSelectMiss": "var a = new int[] { 1, 2, 3, 4 }; return a.Select(v => unchecked(v + x)).Skip(1).Take(2).Contains(unchecked(1 + x)) ? 1 : 0;",
        "SkipTakeWhereHit": "var a = new int[] { 1, 2, 3, 4, 5 }; return a.Where(v => v != 2).Skip(1).Take(2).Contains(4) ? 1 : 0;",
        "SkipTakeWhereMiss": "var a = new int[] { 1, 2, 3, 4, 5 }; return a.Where(v => v != 2).Skip(1).Take(2).Contains(5) ? 1 : 0;",
        "SkipTakeUserListHit": """var u = new UserList(new int[] { 10, x, 30, 40 });
        bool hit = u.Skip(1).Take(2).Contains(x);
        bool miss = u.Skip(1).Take(2).Contains(10);
        return (hit ? 1 : 0) + (miss ? 2 : 0) + u.CountCalls * 10 + u.ItemCalls * 100 + u.EnumCalls * 10000;""",
        "UserCollImplicitHit": """var c = new ImplicitColl(x);
        bool ok = Enumerable.Contains(c, x);
        return (ok ? 1 : 0) + c.ContainsCalls * 10 + c.EnumCalls * 100;""",
        "UserCollImplicitMiss": """var c = new ImplicitColl(x);
        bool ok = Enumerable.Contains(c, unchecked(x + 1));
        return (ok ? 1 : 0) + c.ContainsCalls * 10 + c.EnumCalls * 100;""",
        "UserCollExplicitHit": """var c = new ExplicitColl(x);
        bool ok = Enumerable.Contains(c, x);
        return (ok ? 1 : 0) + c.ContainsCalls * 10 + c.EnumCalls * 100;""",
        "UserCollFault": """var c = new ImplicitColl(x, 1);
        int r = 0;
        try { _ = Enumerable.Contains(c, x); return -95; } catch (FormatException) { r = 100; }
        c.Fault = 0;
        r += Enumerable.Contains(c, x) ? 1 : 0;
        return r + c.ContainsCalls * 10 + c.EnumCalls * 1000;""",
        "UserListDirectHit": """var u = new UserList(new int[] { 7, x, 17 });
        bool ok = Enumerable.Contains(u, x);
        return (ok ? 1 : 0) + u.ContainsCalls * 10 + u.EnumCalls * 100;""",
        "UserEnumCombinedHit": """var e = new CombinedEnum(new int[] { 7, x, 17 });
        bool ok = Enumerable.Contains(e, x);
        return (ok ? 1 : 0) + e.Opens * 10 + e.Moves * 100 + e.Reads * 1000 + e.Closes * 10000;""",
        "UserEnumCombinedMiss": """var e = new CombinedEnum(new int[] { 7, 11, 17 });
        bool ok = Enumerable.Contains(e, (x == 7 || x == 11 || x == 17) ? 99 : x);
        return (ok ? 1 : 0) + e.Opens * 10 + e.Moves * 100 + e.Reads * 1000 + e.Closes * 10000;""",
        "UserEnumSeparateHit": """var e = new SeparateEnum(new int[] { 7, x, 17 });
        bool ok = Enumerable.Contains(e, x);
        return (ok ? 1 : 0) + e.Opens * 10 + e.Moves * 100 + e.Reads * 1000 + e.Closes * 10000;""",
        "UserEnumNullCursor": """var e = new CombinedEnum(new int[] { 7 }, 1);
        int r = 0;
        try { _ = Enumerable.Contains(e, 7); return -94; } catch (NullReferenceException) { r = 100; }
        return r + e.Opens * 10 + e.Closes * 1000;""",
        "UserEnumMoveFault": """var e = new CombinedEnum(new int[] { 7, 11, 17 }, 2);
        int r = 0;
        try { _ = Enumerable.Contains(e, 99); return -93; } catch (FormatException) { r = 100; }
        return r + e.Opens * 10 + e.Moves * 100 + e.Closes * 1000;""",
        "UserEnumCurrentFault": """var e = new CombinedEnum(new int[] { 7, 11, 17 }, 3);
        int r = 0;
        try { _ = Enumerable.Contains(e, 99); return -92; } catch (OverflowException) { r = 100; }
        return r + e.Opens * 10 + e.Reads * 100 + e.Closes * 1000;""",
        "UserEnumDisposeFault": """var e = new CombinedEnum(new int[] { 7, x, 17 }, 4);
        int r = 0;
        try { _ = Enumerable.Contains(e, x); return -91; } catch (ArgumentException) { r = 100; }
        return r + e.Opens * 10 + e.Closes * 1000;""",
        "UserEnumMaskedFault": """var e = new CombinedEnum(new int[] { 7, 11, 17 }, 6);
        int r = 0;
        try
        {
            try { _ = Enumerable.Contains(e, 99); return -90; }
            catch (FormatException) { r = -1; }
        }
        catch (ArgumentException) { r = 100; }
        return r + e.Opens * 10 + e.Moves * 100 + e.Closes * 1000;""",
        "NullSourceRecovery": """IEnumerable<int> s = null;
        int r = 0;
        try { _ = s.Contains(x); return -89; }
        catch (ArgumentNullException e) { r += e.ParamName == "source" ? 100 : 1; }
        var a = new int[] { 7, x, 17 };
        r += Enumerable.Contains(a, x) ? 10 : 0;
        return r;""",
    }
    text, names = caller({n: f"""
    public static int {n}(int x)
    {{
        {body}
    }}""" for n, body in methods.items()})
    return "using System.Collections;\nusing System.Collections.Generic;\n" + text + "\n" + EXTRA_TYPES, names


def small_source():
    switch = 'AppContext.SetSwitch("System.Linq.Enumerable.IsSizeOptimized", true);'
    methods = {
        "SmallWhereHit": f"{switch} var a = new int[] {{ 7, x, 17 }}; return a.Where(v => v != 7).Contains(x) ? 1 : 0;",
        "SmallSelectHit": f"{switch} var a = new int[] {{ 1, 2, 3 }}; return a.Select(v => unchecked(v + x)).Contains(unchecked(2 + x)) ? 1 : 0;",
        "SmallListWhereHit": f"{switch} var l = new List<int>(3) {{ 7, x, 17 }}; return l.Where(v => v != 7).Contains(x) ? 1 : 0;",
        "SmallListSelectHit": f"{switch} var l = new List<int>(3) {{ 1, 2, 3 }}; return l.Select(v => unchecked(v + x)).Contains(unchecked(2 + x)) ? 1 : 0;",
    }
    text, names = caller({n: f"""
    public static int {n}(int x)
    {{
        {body}
    }}""" for n, body in methods.items()})
    return "using System.Collections.Generic;\n" + text, names


def core_parse_bindings(fx):
    with closing(Image(fx / "System.Private.CoreLib.dll", CORE)) as core:
        bound = comparer_bindings(core, hashes=())
        # Verify Type::get_IsValueType -> RuntimeType::IsValueTypeImpl local callvirt.
        raw = bytes.fromhex(core.site("06000ACC", "IL_0001", "06000ACD")[0])
        slot, target = core.method("06000ACD"), core.method("06000880")
        require(raw[:-4] == b"\x6f" and slot.name == target.name == "IsValueTypeImpl" and
                slot.signature == target.signature and target.owner == "System.RuntimeType" and
                target.ordinary_il(), "wrong IsValueTypeImpl slot")
        bound["virtual_calls"].add((CORE, "06000ACC", "IL_0001", "06000ACD", CORE, "06000880", target.full_name))
        return bound


def check_provenance(dispatch, managed, expected_linq, expected_core, parse_kwargs):
    # Ensure ZERO legacy 1002F for Contains (0000000A), Skip (00000031), Take (00000032).
    bad_legacy = [r for r in dispatch if r[2] == "1002F" and r[3] in ("0000000A", "00000031", "00000032")]
    require(not bad_legacy, f"unexpected legacy Contains/Skip/Take dispatch: {bad_legacy[:5]}")
    roots = list(parse_events(managed, **parse_kwargs))
    require(len(roots) > 0, "no managed audit roots recorded")
    linq_seen = Counter()
    core_seen = Counter()
    for root in roots:
        for ev in root.events():
            if ev.event == "enter":
                if ev.row[5] == LINQ:
                    linq_seen[ev.row[6]] += 1
                elif ev.row[5] == CORE:
                    core_seen[ev.row[6]] += 1
    for tok in expected_linq:
        require(linq_seen[tok] > 0, f"missing expected System.Linq enter {tok}")
    for tok in expected_core:
        require(core_seen[tok] > 0, f"missing expected CoreLib enter {tok}")
    return len(roots), len(linq_seen), len(core_seen)


def tamper_linq_method(src_linq, dst_linq, needle):
    data = bytearray(src_linq.read_bytes())
    idx = data.find(needle)
    require(idx >= 0 and data.find(needle, idx + 1) < 0, "unique IL needle not found")
    # Flip 1 byte in the IL body to an invalid/unsupported opcode (0xFE 0x00 / 0x00 nop -> invalid).
    data[idx] ^= 0xFF
    dst_linq.write_bytes(data)


def check(out, fx, hosts):
    dll, names = compile_cases(out / "main", main_source, "SequenceContains")
    ref = oracle(out / "main", "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in ref.items() if k not in PROBES}
    images = dependencies(fx)
    parse_kwargs = core_parse_bindings(fx)

    # 1. Full forward load order.
    res, paths = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(res, data)
    expected_linq = (
        "06000040",  # Enumerable.Contains
        "06000042",  # Enumerable.ContainsIterate
        "0600005D",  # Enumerable.get_IsSizeOptimized
        "06000062",  # Enumerable.TryGetSpan
        "060001DD",  # Iterator`1.Contains
        "06000266",  # RangeIterator`1.Contains
        "0600027D",  # RepeatIterator`1.Contains
        "060002C5",  # ArraySelectIterator`2.Contains
        "060002D4",  # ListSelectIterator`2.Contains
        "0600031B",  # IListSkipTakeSelectIterator`2.Contains
        "06000334",  # IListSkipTakeIterator`1.Contains
        "06000335",  # IListSkipTakeIterator`1.IndexOf
        "06000372",  # IEnumerableWhereIterator`1.Contains
        "06000381",  # ArrayWhereIterator`1.Contains
        "0600038D",  # ListWhereIterator`1.Contains
        "0600039E",  # ArrayWhereSelectIterator`2.Contains (instance)
        "0600039F",  # ArrayWhereSelectIterator`2.Contains (static span)
        "060003AA",  # ListWhereSelectIterator`2.Contains
        "060003B6",  # IEnumerableWhereSelectIterator`2.Contains
        "06000555",  # ThrowHelper.ThrowArgumentNullException
    )
    expected_core = (
        "060002CF",  # Array.IndexOf
        "06000ACC",  # Type.get_IsValueType
        "06000880",  # RuntimeType.IsValueTypeImpl
        "0600814C",  # MethodTable.get_IsValueType
        "0600165C",  # Int32.Equals
        "060019A7",  # MemoryExtensions.IndexOf
        "06001CEA",  # ReadOnlySpan`1.Slice
        "06001ED6",  # SpanHelpers.IndexOfValueType
        "06002838",  # UInt32.CreateTruncating
        "0600A2BE",  # EqualityComparer`1.get_Default
        "0600A2CD",  # GenericEqualityComparer`1.Equals
        "0600A459",  # List`1.Contains
        "0600A46F",  # List`1.GetEnumerator
    )
    roots, l_cnt, c_cnt = check_provenance(read_rows(paths[0]), read_rows(paths[1]), expected_linq, expected_core, parse_kwargs)
    print(f"PASS Contains forward methods={len(data)} rows={len(data)*len(INPUTS)} roots={roots} linq={l_cnt} core={c_cnt}")

    # 2. Reversed load order.
    res_rev, paths_rev = hosts_run(out / "reversed", hosts, dll, list(reversed(images)), data)
    verify_host(res_rev, data)
    check_provenance(read_rows(paths_rev[0]), read_rows(paths_rev[1]), expected_linq, expected_core, parse_kwargs)
    print(f"PASS Contains reversed methods={len(data)} rows={len(data)*len(INPUTS)}")

    # 3. IsSizeOptimized = true (forces Iterator.Contains -> ContainsIterate path for SizeOpt iterators).
    s_dll, s_names = compile_cases(out / "small", small_source, "SmallContains")
    s_ref = oracle(out / "small", "reference", s_dll, s_names, fx / "System.Linq.dll")
    s_data = {k: v for k, v in s_ref.items() if k not in PROBES}
    s_res, s_paths = hosts_run(out / "small_loaded", hosts, s_dll, images, s_data)
    verify_host(s_res, s_data)
    check_provenance(read_rows(s_paths[0]), read_rows(s_paths[1]),
                     ("06000040", "06000042", "0600005D"),
                     ("06000ACC", "0600A2BE", "0600A2CD", "0600165C"), parse_kwargs)
    print(f"PASS Contains IsSizeOptimized=true methods={len(s_data)} rows={len(s_data)*len(INPUTS)}")

    # 4. Bare-load standalone compatibility (no System.Linq.dll -> legacy fallback works).
    bare_names = ("ArrayHit", "ArrayMiss", "ArrayEmpty", "ListHit", "ListMiss", "RangeHit", "RepeatHit")
    bare_data = {k: data[k] for k in bare_names}
    b_res, b_paths = hosts_run(out / "bare", hosts, dll, [], bare_data)
    verify_host(b_res, bare_data)
    require(not read_rows(b_paths[1]), "unexpected managed events in bare mode")
    print(f"PASS Contains bare-load methods={len(bare_data)} rows={len(bare_data)*len(INPUTS)}")

    # 5. Partial dependency isolation (missing System.Runtime.InteropServices.dll).
    no_interop = [p for p in images if p.name != "System.Runtime.InteropServices.dll"]
    part_data = {k: data[k] for k in (
        "ArrayHit", "ListHit", "RangeHit", "RepeatHit", "UserCollImplicitHit",
        "ListWhereSelectHit", "SkipTakeArrayHit")}
    p_res, p_paths = hosts_run(out / "no_interop", hosts, dll, no_interop, part_data)
    verify_host(p_res, part_data, {"ListWhereSelectHit", "SkipTakeArrayHit"}, 5, "missing")
    require(not any(r[2] == "1002F" and r[3] == "0000000A" for r in read_rows(p_paths[0])),
            "legacy Contains downgrade on missing interop")
    print("PASS Contains partial-dep isolation (no System.Runtime.InteropServices)")

    # 6. Refusal: System.Linq loaded without CoreLib -> status=5, 0 managed events.
    no_core = [p for p in images if p.name != "System.Private.CoreLib.dll"]
    sample = {k: data[k] for k in ("ArrayHit", "ListHit", "NullSourceRecovery")}
    nc_res, nc_paths = hosts_run(out / "no_core", hosts, dll, no_core, sample)
    verify_host(nc_res, sample, set(sample), 5, "")
    require(not read_rows(nc_paths[1]), "managed events on missing CoreLib")
    print("PASS Contains refusal (missing CoreLib, 0 events)")

    # 7. Refusal: 1-bit tampered Enumerable.Contains IL -> status=5, 0 managed events.
    tamper_dir = out / "tampered_linq"
    tamper_dir.mkdir(parents=True)
    bad_linq = tamper_dir / "System.Linq.dll"
    # Enumerable.Contains IL prefix: ldarg.0; isinst 1B000014; stloc.0; ldloc.0; brfalse.s +8
    tamper_linq_method(fx / "System.Linq.dll", bad_linq, bytes.fromhex("02751400001B0A062C08"))
    tampered_images = [bad_linq if p.name == "System.Linq.dll" else p for p in images]
    t_res, t_paths = hosts_run(out / "tampered_run", hosts, dll, tampered_images, sample)
    verify_host(t_res, sample, set(sample), 5, "")
    require(not read_rows(t_paths[1]), "managed events on tampered System.Linq.dll")
    print("PASS Contains refusal (tampered System.Linq.dll, 0 events)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    a = parser.parse_args()
    check(a.out.resolve(), a.runtime.resolve(), a.hosts.resolve())
