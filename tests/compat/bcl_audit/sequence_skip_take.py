"""Verify original .NET 10.0.14 System.Linq.Enumerable.Skip/Take<Int32> IL execution."""
import argparse
from collections import Counter
from pathlib import Path
import sys

for _p in (Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit", Path.cwd() / "tools/compat/bcl_audit"):
    if _p.is_dir():
        sys.path.insert(0, str(_p))

from contextlib import closing
from joint_pe import Image
from linked_events import LinkedFrame, parse_events
from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host
from time_comparers import bindings as comparer_bindings


EXTRA_TYPES = r"""
sealed class UserList : IList<int>
{
    public int CountCalls, ItemCalls, EnumCalls, Fault;
    readonly int[] _items;
    public UserList(int[] items, int fault = 0) { _items = items; Fault = fault; }
    public int Count { get { ++CountCalls; return _items.Length; } }
    public bool IsReadOnly => true;
    public int this[int index]
    {
        get
        {
            ++ItemCalls;
            GC.Collect();
            if (Fault == 1 && ItemCalls == 2) throw new FormatException();
            return _items[index];
        }
        set => throw new NotSupportedException();
    }
    public bool Contains(int item) => throw new NotSupportedException();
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

sealed class NonListCollection : ICollection<int>
{
    public int Opens, Moves, Reads, Closes;
    readonly int[] _items;
    public NonListCollection(int[] items) => _items = items;
    public int Count => _items.Length;
    public bool IsReadOnly => true;
    public void Add(int item) => throw new NotSupportedException();
    public void Clear() => throw new NotSupportedException();
    public bool Contains(int item) => throw new NotSupportedException();
    public void CopyTo(int[] array, int arrayIndex) => throw new NotSupportedException();
    public bool Remove(int item) => throw new NotSupportedException();
    public IEnumerator<int> GetEnumerator() { ++Opens; return new Cursor(this); }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    sealed class Cursor : IEnumerator<int>
    {
        readonly NonListCollection _owner;
        int _idx = -1;
        public Cursor(NonListCollection owner) => _owner = owner;
        public bool MoveNext() { ++_owner.Moves; GC.Collect(); return ++_idx < _owner._items.Length; }
        public int Current { get { ++_owner.Reads; return _owner._items[_idx]; } }
        object IEnumerator.Current => Current;
        public void Dispose() { ++_owner.Closes; }
        public void Reset() => throw new NotSupportedException();
    }
}

sealed class CombinedEnum : IEnumerable<int>, IEnumerator<int>
{
    public int Opens, Moves, Reads, Closes, Fault;
    readonly int[] _data;
    int _idx = -1;
    public CombinedEnum(int[] data, int fault = 0) { _data = data; Fault = fault; }
    public IEnumerator<int> GetEnumerator() { ++Opens; return this; }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool MoveNext()
    {
        ++Moves;
        GC.Collect();
        if (Fault == 1 && Moves == 1) throw new FormatException();
        if (Fault == 2 && Moves == 3) throw new FormatException();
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
        if (Fault == 4) throw new ArgumentException();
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
        "ArraySkipNormal": "int v = x & 1023; var a = new int[] { 1, v, 5, 9, 11 }; return a.Skip(2).Sum();",
        "ArrayTakeNormal": "int v = x & 1023; var a = new int[] { 1, v, 5, 9, 11 }; return a.Take(3).Sum();",
        "ArraySkipTake": "int v = x & 1023; var a = new int[] { 1, v, 5, 9, 11 }; return a.Skip(1).Take(3).Sum();",
        "ArrayTakeSkip": "int v = x & 1023; var a = new int[] { 1, v, 5, 9, 11 }; return a.Take(4).Skip(2).Sum();",
        "ArraySkipZeroNeg": "int v = x & 1023; var a = new int[] { 3, v, 9 }; return a.Skip(0).Sum() + a.Skip(-5).Sum();",
        "ArrayTakeZeroNeg": "int v = x & 1023; var a = new int[] { 3, v, 9 }; return a.Take(0).Sum() + a.Take(-7).Sum();",
        "ArraySkipPastEnd": "int v = x & 1023; var a = new int[] { 3, v, 9 }; return a.Skip(10).Sum();",
        "ArrayTakePastEnd": "int v = x & 1023; var a = new int[] { 3, v, 9 }; return a.Take(10).Sum();",
        "ArrayEmptySkipTake": "var a = new int[0]; return a.Skip(0).Sum() + a.Skip(2).Sum() + a.Take(0).Sum() + a.Take(2).Sum();",
        "ArraySkipSkipOverflow": "var a = new int[] { 3, 5, 9 }; return a.Skip(int.MaxValue - 1).Skip(5).Sum();",
        "ArrayTakeTakeMin": "int v = x & 1023; var a = new int[] { 1, v, 5, 9, 11 }; return a.Take(4).Take(2).Sum() + a.Take(2).Take(10).Sum();",
        "ArraySkipTakeOverflow": "var a = new int[] { 3, 5, 9 }; return a.Skip(int.MaxValue - 2).Take(10).Sum();",
        "ListSkipTake": "int v = x & 1023; var l = new List<int>(5) { 1, v, 5, 9, 11 }; return l.Skip(1).Take(3).Sum();",
        "ListEmptySkipTake": "var l = new List<int>(); return l.Skip(1).Take(2).Sum() + l.Skip(0).Sum() + l.Take(0).Sum();",
        "ListDeferredAddSkipZero": """int v = x & 1023; var l = new List<int> { 3, v };
        var q = l.Skip(0);
        l.Add(11);
        return q.Sum();""",
        "ListDeferredAddTake": """int v = x & 1023; var l = new List<int> { 3, v };
        var q = l.Take(4);
        l.Add(11);
        return q.Sum();""",
        "ListWidenedIList": "int v = x & 1023; IList<int> l = new List<int> { 1, v, 5, 9 }; return l.Skip(1).Take(2).Sum();",
        "ListWidenedIReadOnlyList": "int v = x & 1023; IReadOnlyList<int> l = new List<int> { 1, v, 5, 9 }; return l.Skip(1).Take(2).Sum();",
        "RangeSkipTake": "int v = x & 63; return Enumerable.Range(v, 10).Skip(2).Take(4).Sum();",
        "RangeSkipZero": "int v = x & 63; return Enumerable.Range(v, 4).Skip(0).Sum();",
        "RangeSkipAll": "int v = x & 63; return Enumerable.Range(v, 4).Skip(4).Sum() + Enumerable.Range(v, 4).Skip(9).Sum();",
        "RangeTakeMore": "int v = x & 63; return Enumerable.Range(v, 4).Take(10).Sum();",
        "RangeEmptySkipTake": "return Enumerable.Range(x, 0).Skip(1).Take(2).Sum();",
        "RangeMaxBoundary": """var q = Enumerable.Range(int.MaxValue - 4, 5).Skip(2).Take(3);
        return (q.Contains(int.MaxValue - 2) ? 1 : 0) + (q.Contains(int.MaxValue) ? 2 : 0) + (q.Contains(int.MaxValue - 3) ? 4 : 0);""",
        "RepeatSkipTake": "int v = x & 63; return Enumerable.Repeat(v, 10).Skip(3).Take(4).Sum();",
        "RepeatSkipZero": "int v = x & 63; return Enumerable.Repeat(v, 4).Skip(0).Sum();",
        "RepeatSkipAll": "int v = x & 63; return Enumerable.Repeat(v, 4).Skip(4).Sum() + Enumerable.Repeat(v, 4).Skip(9).Sum();",
        "RepeatTakeMore": "int v = x & 63; return Enumerable.Repeat(v, 4).Take(10).Sum();",
        "RepeatEmptySkipTake": "return Enumerable.Repeat(x, 0).Skip(1).Take(2).Sum();",
        "WhereSkipTakeSum": "int v = x & 63; var a = new int[] { 1, 2, v, 4, 5, 6 }; return a.Where(z => z != 1).Skip(1).Take(3).Sum();",
        "ListWhereSkipTakeSum": "int v = x & 63; var l = new List<int> { 1, 2, v, 4, 5, 6 }; return l.Where(z => z != 1).Skip(1).Take(3).Sum();",
        "WhereSkipTakeWhereSum": "int v = x & 63; var a = new int[] { 1, 2, v, 4, 5, 6 }; return a.Where(z => z != 1).Skip(1).Take(4).Where(z => z != 5).Sum();",
        "WhereSkipSkipOverflow": "var a = new int[] { 1, 2, 3 }; return a.Where(z => z > 0).Skip(int.MaxValue - 1).Skip(5).Sum();",
        "WhereSkipTakeTakeMore": "int v = x & 63; var a = new int[] { 1, 2, v, 4, 5 }; return a.Where(z => z > 0).Skip(1).Take(2).Take(10).Sum();",
        "WhereSkipTakeSkipPast": "int v = x & 63; var a = new int[] { 1, 2, v, 4, 5 }; return a.Where(z => z > 0).Skip(1).Take(2).Skip(5).Sum();",
        "ArraySelectSkipTakeSum": "int v = x & 63; var a = new int[] { 1, 2, 3, 4, 5 }; return a.Select(z => z + v).Skip(1).Take(3).Sum();",
        "ArraySelectSkipPastEnd": "int v = x & 63; var a = new int[] { 1, 2, 3 }; return a.Select(z => z + v).Skip(5).Sum();",
        "ArraySelectTakeMore": "int v = x & 63; var a = new int[] { 1, 2, 3 }; return a.Select(z => z + v).Take(10).Sum();",
        "ArraySelectSkipTakeWhereSum": "int v = x & 63; var a = new int[] { 1, 2, 3, 4, 5 }; return a.Select(z => z + v).Skip(1).Take(3).Where(z => z != 3 + v).Sum();",
        "ListSelectSkipTakeSum": "int v = x & 63; var l = new List<int> { 1, 2, 3, 4, 5 }; return l.Select(z => z + v).Skip(1).Take(3).Sum();",
        "WhereSelectSkipTakeSum": "int v = x & 63; var a = new int[] { 1, 2, 3, 4, 5, 6 }; return a.Where(z => z != 2).Select(z => z + v).Skip(1).Take(3).Sum();",
        "UserListSkipTake": """int v = x & 63; var u = new UserList(new int[] { 10, v, 30, 40, 50 });
        int s = u.Skip(1).Take(3).Sum();
        return s + u.CountCalls * 1000 + u.ItemCalls * 10000 + u.EnumCalls * 100000;""",
        "UserListSkipZeroTakeZero": """int v = x & 63; var u = new UserList(new int[] { 10, v, 30 });
        int s1 = u.Skip(0).Sum();
        int s2 = u.Take(0).Sum();
        return s1 + s2 + u.EnumCalls * 10000;""",
        "UserListFault": """var u = new UserList(new int[] { 10, 20, 30, 40 }, 1);
        int r = 0;
        try { _ = u.Skip(1).Take(3).Sum(); return -99; } catch (FormatException) { r = 100; }
        return r + u.ItemCalls * 10 + u.EnumCalls * 1000;""",
        "UserListGcRoot": """int v = x & 63;
        IEnumerable<int> q;
        {
            var u = new UserList(new int[] { 10, v, 30, 40 });
            q = u.Skip(1).Take(2);
        }
        GC.Collect();
        return q.Sum();""",
        "UserEnumCombinedSkipTake": """int v = x & 63; var e = new CombinedEnum(new int[] { 10, v, 30, 40, 50 });
        int s = e.Skip(1).Take(2).Sum();
        return s + e.Opens * 1000 + e.Moves * 10000 + e.Reads * 100000 + e.Closes * 1000000;""",
        "UserEnumSeparateSkipTake": """int v = x & 63; var e = new SeparateEnum(new int[] { 10, v, 30, 40, 50 });
        int s = e.Skip(1).Take(2).Sum();
        return s + e.Opens * 1000 + e.Moves * 10000 + e.Reads * 100000 + e.Closes * 1000000;""",
        "UserNonListCollSkipTake": """int v = x & 63; var c = new NonListCollection(new int[] { 10, v, 30, 40, 50 });
        int s = c.Skip(1).Take(2).Sum();
        return s + c.Opens * 1000 + c.Moves * 10000 + c.Reads * 100000 + c.Closes * 1000000;""",
        "UserEnumSkipZeroTakeZero": """int v = x & 63; var e = new SeparateEnum(new int[] { 10, v, 30 });
        int s0 = e.Take(0).Sum();
        int opensAfterTake0 = e.Opens;
        int s1 = e.Skip(0).Sum();
        return s0 + s1 + opensAfterTake0 * 1000 + e.Opens * 10000 + e.Closes * 100000;""",
        "UserEnumMoveFaultInSkip": """var e = new CombinedEnum(new int[] { 10, 20, 30, 40 }, 1);
        int r = 0;
        try { _ = e.Skip(2).Take(2).Sum(); return -98; } catch (FormatException) { r = 100; }
        return r + e.Opens * 10 + e.Moves * 1000 + e.Closes * 10000;""",
        "UserEnumMoveFaultInTake": """var e = new CombinedEnum(new int[] { 10, 20, 30, 40 }, 2);
        int r = 0;
        try { _ = e.Skip(1).Take(3).Sum(); return -97; } catch (FormatException) { r = 100; }
        return r + e.Opens * 10 + e.Moves * 1000 + e.Closes * 10000;""",
        "UserEnumCurrentFault": """var e = new CombinedEnum(new int[] { 10, 20, 30, 40 }, 3);
        int r = 0;
        try { _ = e.Skip(1).Take(3).Sum(); return -96; } catch (OverflowException) { r = 100; }
        return r + e.Opens * 10 + e.Reads * 1000 + e.Closes * 10000;""",
        "UserEnumDisposeFault": """var e = new CombinedEnum(new int[] { 10, 20, 30, 40 }, 4);
        int r = 0;
        try { _ = e.Skip(1).Take(2).Sum(); return -95; } catch (ArgumentException) { r = 100; }
        return r + e.Opens * 10 + e.Closes * 1000;""",
        "UserEnumGcRoot": """int v = x & 63;
        IEnumerable<int> q;
        {
            var e = new SeparateEnum(new int[] { 10, v, 30, 40 });
            q = e.Skip(1).Take(2);
        }
        GC.Collect();
        return q.Sum();""",
        "ReEnumerateIListSkipTake": """int v = x & 63; var a = new int[] { 1, v, 5, 9, 11 };
        var q = a.Skip(1).Take(3);
        return q.Sum() * 2 + q.Sum();""",
        "ReEnumerateIEnumSkipTake": """int v = x & 63; var a = new int[] { 1, 2, v, 4, 5, 6 };
        var q = a.Where(z => z != 1).Skip(1).Take(3);
        return q.Sum() * 2 + q.Sum();""",
        "ReEnumerateSelectSkipTake": """int v = x & 63; var a = new int[] { 1, 2, 3, 4, 5 };
        var q = a.Select(z => z + v).Skip(1).Take(2);
        return q.Sum() * 2 + q.Sum();""",
        "ConsumersMix": """int v = x & 63; var a = new int[] { 1, v, 5, 9, 11 };
        var q = a.Skip(1).Take(3);
        int sum = q.Sum();
        int cnt = (int)q.LongCount();
        bool has = q.Contains(5);
        int[] arr = q.ToArray();
        return sum + cnt * 100 + (has ? 10 : 0) + arr.Length * 1000 + arr[0];""",
        "NullSkipTakeRecovery": """IEnumerable<int> s = null;
        int r = 0;
        try { _ = s.Skip(1); return -94; } catch (ArgumentNullException e) { r += e.ParamName == "source" ? 1 : 0; }
        try { _ = s.Skip(0); return -93; } catch (ArgumentNullException e) { r += e.ParamName == "source" ? 2 : 0; }
        try { _ = s.Take(1); return -92; } catch (ArgumentNullException e) { r += e.ParamName == "source" ? 4 : 0; }
        try { _ = s.Take(0); return -91; } catch (ArgumentNullException e) { r += e.ParamName == "source" ? 8 : 0; }
        int v = x & 63;
        r += (new int[] { 1, v, 5 }).Skip(1).Take(2).Sum() * 100;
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
        "SmallWhereSkipTake": f"{switch} int v = x & 63; var a = new int[] {{ 1, 2, v, 4, 5 }}; return a.Where(z => z != 1).Skip(1).Take(2).Sum();",
        "SmallSelectSkipTake": f"{switch} int v = x & 63; var a = new int[] {{ 1, 2, 3, 4 }}; return a.Select(z => z + v).Skip(1).Take(2).Sum();",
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
        raw = bytes.fromhex(core.site("06000ACC", "IL_0001", "06000ACD")[0])
        slot, target = core.method("06000ACD"), core.method("06000880")
        require(raw[:-4] == b"\x6f" and slot.name == target.name == "IsValueTypeImpl" and
                slot.signature == target.signature and target.owner == "System.RuntimeType" and
                target.ordinary_il(), "wrong IsValueTypeImpl slot")
        bound["virtual_calls"].add((CORE, "06000ACC", "IL_0001", "06000ACD", CORE, "06000880", target.full_name))
        return bound


def check_provenance(dispatch, managed, expected_linq, expected_core, parse_kwargs):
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
    data[idx] ^= 0xFF
    dst_linq.write_bytes(data)


def check(out, fx, hosts):
    dll, names = compile_cases(out / "main", main_source, "SequenceSkipTake")
    ref = oracle(out / "main", "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in ref.items() if k not in PROBES}
    images = dependencies(fx)
    parse_kwargs = core_parse_bindings(fx)

    # 1. Full forward load order.
    res, paths = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(res, data)
    expected_linq = (
        "0600005F",  # Enumerable.Empty
        "06000060",  # Enumerable.IsEmptyArray
        "06000106",  # Enumerable.Skip
        "0600010C",  # Enumerable.SpeedOptimizedSkipIterator
        "06000127",  # Enumerable.Take
        "0600012F",  # Enumerable.SpeedOptimizedTakeIterator
        "060001D8",  # Iterator`1.Skip
        "06000261",  # RangeIterator`1.Skip
        "06000262",  # RangeIterator`1.Take
        "06000278",  # RepeatIterator`1.Skip
        "06000279",  # RepeatIterator`1.Take
        "060002C0",  # ArraySelectIterator`2.Skip
        "060002C1",  # ArraySelectIterator`2.Take
        "060002CF",  # ListSelectIterator`2.Skip
        "0600030D",  # IListSkipTakeSelectIterator`2..ctor
        "0600030E",  # IListSkipTakeSelectIterator`2.Clone
        "0600030F",  # IListSkipTakeSelectIterator`2.MoveNext
        "06000312",  # IListSkipTakeSelectIterator`2.Take
        "06000324",  # IListSkipTakeIterator`1..ctor
        "06000325",  # IListSkipTakeIterator`1.Clone
        "06000326",  # IListSkipTakeIterator`1.MoveNext
        "06000328",  # IListSkipTakeIterator`1.Skip
        "06000329",  # IListSkipTakeIterator`1.Take
        "0600033E",  # IEnumerableSkipTakeIterator`1..ctor
        "0600033F",  # IEnumerableSkipTakeIterator`1.get_HasLimit
        "06000340",  # IEnumerableSkipTakeIterator`1.get_Limit
        "06000341",  # IEnumerableSkipTakeIterator`1.Clone
        "06000342",  # IEnumerableSkipTakeIterator`1.Dispose
        "06000344",  # IEnumerableSkipTakeIterator`1.MoveNext
        "06000345",  # IEnumerableSkipTakeIterator`1.Skip
        "06000346",  # IEnumerableSkipTakeIterator`1.Take
        "0600034C",  # IEnumerableSkipTakeIterator`1.SkipBeforeFirst
        "0600034D",  # IEnumerableSkipTakeIterator`1.SkipBefore
        "0600034E",  # IEnumerableSkipTakeIterator`1.SkipAndCount(int)
        "0600034F",  # IEnumerableSkipTakeIterator`1.SkipAndCount(uint)
        "06000555",  # ThrowHelper.ThrowArgumentNullException
    )
    expected_core = (
        "060002BC",  # Array.Empty
        "06000311",  # SZArrayHelper.get_Count
        "06000312",  # SZArrayHelper.get_Item
        "0600A445",  # List`1.get_Count
        "0600A44B",  # List`1.get_Item
    )
    roots, l_cnt, c_cnt = check_provenance(read_rows(paths[0]), read_rows(paths[1]), expected_linq, expected_core, parse_kwargs)
    print(f"PASS Skip/Take forward methods={len(data)} rows={len(data)*len(INPUTS)} roots={roots} linq={l_cnt} core={c_cnt}")

    # 2. Reversed load order.
    res_rev, paths_rev = hosts_run(out / "reversed", hosts, dll, list(reversed(images)), data)
    verify_host(res_rev, data)
    check_provenance(read_rows(paths_rev[0]), read_rows(paths_rev[1]), expected_linq, expected_core, parse_kwargs)
    print(f"PASS Skip/Take reversed methods={len(data)} rows={len(data)*len(INPUTS)}")

    # 3. IsSizeOptimized = true.
    s_dll, s_names = compile_cases(out / "small", small_source, "SmallSkipTake")
    s_ref = oracle(out / "small", "reference", s_dll, s_names, fx / "System.Linq.dll")
    s_data = {k: v for k, v in s_ref.items() if k not in PROBES}
    s_res, s_paths = hosts_run(out / "small_loaded", hosts, s_dll, images, s_data)
    verify_host(s_res, s_data)
    check_provenance(read_rows(s_paths[0]), read_rows(s_paths[1]),
                     ("0600005D", "06000106", "06000127", "0600033E", "06000344"),
                     ("060016B0", "0600167F"), parse_kwargs)
    print(f"PASS Skip/Take IsSizeOptimized=true methods={len(s_data)} rows={len(s_data)*len(INPUTS)}")

    # 4. Bare-load standalone compatibility (no System.Linq.dll).
    bare_names = ("ArraySkipNormal", "ArrayTakeNormal", "ArraySkipTake", "ListSkipTake",
                  "RangeSkipTake", "RepeatSkipTake")
    bare_data = {k: data[k] for k in bare_names}
    b_res, b_paths = hosts_run(out / "bare", hosts, dll, [], bare_data)
    verify_host(b_res, bare_data)
    require(not read_rows(b_paths[1]), "unexpected managed events in bare mode")
    print(f"PASS Skip/Take bare-load methods={len(bare_data)} rows={len(bare_data)*len(INPUTS)}")

    # 5. Refusal: System.Linq loaded without CoreLib -> status=5, 0 managed events.
    no_core = [p for p in images if p.name != "System.Private.CoreLib.dll"]
    sample = {k: data[k] for k in ("ArraySkipTake", "ListSkipTake", "NullSkipTakeRecovery")}
    nc_res, nc_paths = hosts_run(out / "no_core", hosts, dll, no_core, sample)
    verify_host(nc_res, sample, set(sample), 5, "")
    require(not read_rows(nc_paths[1]), "managed events on missing CoreLib")
    print("PASS Skip/Take refusal (missing CoreLib, 0 events)")

    # 6. Refusal: 1-bit tampered Enumerable.Skip & Take IL -> status=5, 0 managed events.
    tamper_dir = out / "tampered_skip"
    tamper_dir.mkdir(parents=True)
    bad_skip = tamper_dir / "System.Linq.dll"
    # Enumerable.Skip IL prefix: ldarg.0; brtrue.s +7; ldc.i4.s 17; call 06000555; ldarg.0; call 2B00002A; brfalse.s +6; call 2B000035; ret; ldarg.1; ldc.i4.0; bgt.s
    tamper_linq_method(fx / "System.Linq.dll", bad_skip, bytes.fromhex("022D071F11285505000602282A00002B2C06283500002B2A031630"))
    tampered_skip_images = [bad_skip if p.name == "System.Linq.dll" else p for p in images]
    ts_res, ts_paths = hosts_run(out / "tampered_skip_run", hosts, dll, tampered_skip_images,
                                 {"ArraySkipNormal": data["ArraySkipNormal"]})
    verify_host(ts_res, {"ArraySkipNormal": data["ArraySkipNormal"]}, {"ArraySkipNormal"}, 5, "")
    require(not read_rows(ts_paths[1]), "managed events on tampered Skip")

    tamper_take_dir = out / "tampered_take"
    tamper_take_dir.mkdir(parents=True)
    bad_take = tamper_take_dir / "System.Linq.dll"
    # Enumerable.Take IL prefix: ldarg.0; brtrue.s +7; ldc.i4.s 17; call 06000555; ldarg.1; ldc.i4.0; ble.s +8
    tamper_linq_method(fx / "System.Linq.dll", bad_take, bytes.fromhex("022D071F1128550500060316310802282A00002B"))
    tampered_take_images = [bad_take if p.name == "System.Linq.dll" else p for p in images]
    tt_res, tt_paths = hosts_run(out / "tampered_take_run", hosts, dll, tampered_take_images,
                                 {"ArrayTakeNormal": data["ArrayTakeNormal"]})
    verify_host(tt_res, {"ArrayTakeNormal": data["ArrayTakeNormal"]}, {"ArrayTakeNormal"}, 5, "")
    require(not read_rows(tt_paths[1]), "managed events on tampered Take")
    print("PASS Skip/Take refusals (tampered Skip & tampered Take, 0 events)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    a = parser.parse_args()
    check(a.out.resolve(), a.runtime.resolve(), a.hosts.resolve())
