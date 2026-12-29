"""Audit Single and SingleOrDefault over user IList<int>, ICollection<int>, and separate enumerators."""
import argparse
from collections import Counter
from pathlib import Path
import sys

ROOT_DIR = Path(__file__).resolve()
for _parent in ROOT_DIR.parents:
    if (_parent / "tests/compat/bcl_audit/sum_int64.py").is_file():
        sys.path.insert(0, str(_parent / "tests/compat/bcl_audit"))
        sys.path.insert(0, str(_parent / "tools/compat/bcl_audit"))
        break

from element_at_collection import callback
from element_at_index import child
from linked_events import LinkedEvent, LinkedFrame, parse_events
from list_endpoint_values import check_error
from migration import require
from single_predicate import exception_path, prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


ROOTS = {
    "Single": "060000FE",
    "Default": "06000100",
    "Explicit": "06000101",
    "PredSingle": "060000FF",
    "PredDefault": "06000102",
    "PredExplicit": "06000103",
}
NON_PRED = ("Single", "Default", "Explicit")
PRED = ("PredSingle", "PredDefault", "PredExplicit")
LEGACY_OPS = {"00000003", "00000009", "00000017", "0000001A"}

USER_TYPES = r"""
sealed class DirectList : IList<int>
{
    public int Seed, Reported, Fault, Counts, Items, Opens;
    public int Count
    {
        get
        {
            ++Counts;
            GC.Collect();
            if (Fault == 1) throw new FormatException();
            return Reported;
        }
    }
    public int this[int index]
    {
        get
        {
            ++Items;
            GC.Collect();
            if (Fault == 2) throw new ArgumentException();
            return unchecked(Seed + 31 * index + 7 * Counts);
        }
        set => throw new NotSupportedException();
    }
    public IEnumerator<int> GetEnumerator() { ++Opens; throw new NotSupportedException(); }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool IsReadOnly => true;
    public void Add(int item) => throw new NotSupportedException();
    public void Clear() => throw new NotSupportedException();
    public bool Contains(int item) => throw new NotSupportedException();
    public void CopyTo(int[] array, int index) => throw new NotSupportedException();
    public bool Remove(int item) => throw new NotSupportedException();
    public int IndexOf(int item) => throw new NotSupportedException();
    public void Insert(int index, int item) => throw new NotSupportedException();
    public void RemoveAt(int index) => throw new NotSupportedException();
}

sealed class ExplicitList : IList<int>
{
    public int Seed, Reported, Limit, Fault, Counts, Items, Opens, Moves, Reads, Closes;
    public int Count => -901;
    public int this[int index] => -902;
    int ICollection<int>.Count
    {
        get
        {
            ++Counts;
            GC.Collect();
            if (Fault == 1) throw new FormatException();
            return Reported;
        }
    }
    int IList<int>.this[int index]
    {
        get
        {
            ++Items;
            GC.Collect();
            if (Fault == 2) throw new ArgumentException();
            return unchecked(Seed - 19 * index + 11 * Counts);
        }
        set => throw new NotSupportedException();
    }
    public IEnumerator<int> GetEnumerator()
    {
        ++Opens;
        if (Fault == 3) throw new FormatException();
        return new ListIter(this);
    }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool IsReadOnly => true;
    public void Add(int item) => throw new NotSupportedException();
    public void Clear() => throw new NotSupportedException();
    public bool Contains(int item) => throw new NotSupportedException();
    public void CopyTo(int[] array, int index) => throw new NotSupportedException();
    public bool Remove(int item) => throw new NotSupportedException();
    public int IndexOf(int item) => throw new NotSupportedException();
    public void Insert(int index, int item) => throw new NotSupportedException();
    public void RemoveAt(int index) => throw new NotSupportedException();
}

sealed class ListIter : IEnumerator<int>
{
    readonly ExplicitList owner;
    int pos;
    public ListIter(ExplicitList o) => owner = o;
    public bool MoveNext()
    {
        ++owner.Moves;
        if ((owner.Fault == 4 || owner.Fault == 7) && owner.Moves == 2) throw new FormatException();
        return ++pos <= owner.Limit;
    }
    public int Current
    {
        get
        {
            ++owner.Reads;
            GC.Collect();
            if (owner.Fault == 5) throw new FormatException();
            return unchecked(owner.Seed + pos * 13);
        }
    }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose()
    {
        ++owner.Closes;
        if (owner.Fault == 6 || owner.Fault == 7) throw new ArgumentException();
    }
}

sealed class SeparateCollection : ICollection<int>
{
    public int Seed, Limit, Fault, Counts, Opens, Moves, Reads, Closes;
    int ICollection<int>.Count { get { ++Counts; throw new NotSupportedException(); } }
    public bool IsReadOnly => true;
    public void Add(int item) => throw new NotSupportedException();
    public void Clear() => throw new NotSupportedException();
    public bool Contains(int item) => throw new NotSupportedException();
    public void CopyTo(int[] array, int index) => throw new NotSupportedException();
    public bool Remove(int item) => throw new NotSupportedException();
    public IEnumerator<int> GetEnumerator()
    {
        ++Opens;
        if (Fault == 1) throw new FormatException();
        return new CollIter(this);
    }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
}

sealed class CollIter : IEnumerator<int>
{
    readonly SeparateCollection owner;
    int pos;
    public CollIter(SeparateCollection o) => owner = o;
    public bool MoveNext()
    {
        ++owner.Moves;
        if ((owner.Fault == 2 || owner.Fault == 5) && owner.Moves == 2) throw new FormatException();
        return ++pos <= owner.Limit;
    }
    public int Current
    {
        get
        {
            ++owner.Reads;
            GC.Collect();
            if (owner.Fault == 3) throw new FormatException();
            return unchecked(owner.Seed + pos * 23);
        }
    }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose()
    {
        ++owner.Closes;
        if (owner.Fault == 4 || owner.Fault == 5) throw new ArgumentException();
    }
}

sealed class SeparateCursor : IEnumerable<int>
{
    public int Seed, Limit, Fault, Opens, Moves, Reads, Closes;
    public IEnumerator<int> GetEnumerator()
    {
        ++Opens;
        if (Fault == 1) throw new FormatException();
        return new CursorIter(this);
    }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
}

sealed class CursorIter : IEnumerator<int>
{
    readonly SeparateCursor owner;
    int pos;
    public CursorIter(SeparateCursor o) => owner = o;
    public bool MoveNext()
    {
        ++owner.Moves;
        if (owner.Fault == 2 && owner.Moves == 2) throw new FormatException();
        return ++pos <= owner.Limit;
    }
    public int Current
    {
        get
        {
            ++owner.Reads;
            GC.Collect();
            return unchecked(owner.Seed + pos * 41);
        }
    }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose()
    {
        ++owner.Closes;
        if (owner.Fault == 4) throw new ArgumentException();
    }
}
"""


def _call_expr(kind, target="q", pred="match"):
    if kind == "Single":
        return f"{target}.Single()"
    if kind == "Default":
        return f"{target}.SingleOrDefault()"
    if kind == "Explicit":
        return f"{target}.SingleOrDefault(~x)"
    if kind == "PredSingle":
        return f"{target}.Single({pred})"
    if kind == "PredDefault":
        return f"{target}.SingleOrDefault({pred})"
    return f"{target}.SingleOrDefault({pred}, ~x)"


def source():
    methods = {}
    # 1. User IList<int> (DirectList & ExplicitList) non-predicate overloads
    for kind in NON_PRED:
        call = _call_expr(kind)
        for owner in ("DirectList", "ExplicitList"):
            for case, count, fault in (
                ("Empty", 0, 0),
                ("One", 1, 0),
                ("Two", 2, 0),
                ("Neg", -1, 0),
                ("CountFault", 1, 1),
                ("ItemFault", 1, 2),
            ):
                methods[f"{kind}{owner}{case}"] = f"""var q = new {owner}();
        q.Seed = x; q.Reported = {count}; q.Fault = {fault};
        int result;
        try {{ result = {call}; }}
        catch (InvalidOperationException e) {{ result = e.Message.Length; }}
        catch (FormatException) when (q.Items == 0 && q.Opens == 0) {{ result = -41; }}
        catch (ArgumentException) when (q.Items == 1 && q.Opens == 0) {{ result = -42; }}
        catch (Exception) {{ return -43; }}
        return unchecked(result + q.Counts * 1000 + q.Items * 10000 + q.Opens * 100000);"""
        # Recovery on DirectList after CountFault
        methods[f"{kind}DirectListRecover"] = f"""var q = new DirectList();
        q.Seed = x; q.Reported = 1; q.Fault = 1;
        try {{ {call}; return -44; }}
        catch (FormatException) {{ q.Fault = 0; }}
        int result = {call};
        return unchecked(result + q.Counts * 1000 + q.Items * 10000 + q.Opens * 100000);"""

        # 2. User ICollection<int> (NOT IList<int>): MUST enumerate and NEVER call Count!
        # Also checks first-pass filter timing: MoreThanOneElement fires AFTER Dispose (Closes==1),
        # while MoveFault/ReadFault fire BEFORE Dispose (Closes==0)!
        for case, limit, fault, expect_closed in (
            ("Empty", 0, 0, 1),
            ("One", 1, 0, 1),
            ("Many", 3, 0, 1),
            ("OpenFault", 2, 1, 0),
            ("MoveFault", 2, 2, 0),
            ("ReadFault", 2, 3, 0),
            ("CloseFault", 1, 4, 1),
            ("ReplaceFault", 2, 5, 1),
        ):
            methods[f"{kind}Coll{case}"] = f"""var q = new SeparateCollection();
        q.Seed = x; q.Limit = {limit}; q.Fault = {fault};
        int result;
        try {{ result = {call}; }}
        catch (InvalidOperationException e) when (q.Closes == {expect_closed}) {{ result = e.Message.Length; }}
        catch (FormatException) when (q.Closes == {expect_closed}) {{ result = -51; }}
        catch (ArgumentException) when (q.Closes == {expect_closed}) {{ result = -52; }}
        catch (Exception) {{ return -53; }}
        return unchecked(result + q.Counts * 10 + q.Opens * 100 + q.Moves * 1000 + q.Reads * 10000 + q.Closes * 100000);"""

        # 3. SeparateCursor (IEnumerable<int> + separate IEnumerator<int>)
        for case, limit, fault in (("Empty", 0, 0), ("One", 1, 0), ("Many", 3, 0), ("MoveFault", 2, 2)):
            methods[f"{kind}Sep{case}"] = f"""var q = new SeparateCursor();
        q.Seed = x; q.Limit = {limit}; q.Fault = {fault};
        int result;
        try {{ result = {call}; }}
        catch (InvalidOperationException e) when (q.Closes == 1) {{ result = e.Message.Length; }}
        catch (FormatException) when (q.Closes == 0) {{ result = -61; }}
        catch (Exception) {{ return -63; }}
        return unchecked(result + q.Opens * 100 + q.Moves * 1000 + q.Reads * 10000 + q.Closes * 100000);"""

    # 4. Predicate Single/SingleOrDefault over ExplicitList (IList<int> + separate iter), SeparateCollection, SeparateCursor
    for kind in PRED:
        call = _call_expr(kind)
        for owner, setup_extra in (
            ("ExplicitList", "q.Reported = 1; "),
            ("SeparateCollection", ""),
            ("SeparateCursor", ""),
        ):
            # In predicate TryGetSingle(06000105), MoreThanOneMatch & predicate throw are INSIDE try (Closes==0)!
            # NoMatch is thrown in outer wrapper AFTER Dispose (Closes==1)!
            for case, limit, match, expect_closed in (
                ("One", 3, "return ++mcalls == 2;", 1),
                ("Miss", 3, "++mcalls; return false;", 1),
                ("Many", 4, "if (++mcalls > 3) throw new ArgumentException(); return mcalls == 1 || mcalls == 3;", 0),
                ("Throw", 3, "if (++mcalls == 2) throw new FormatException(); return mcalls == 1;", 0),
            ):
                counts_term = "q.Counts * 10 + " if owner != "SeparateCursor" else ""
                items_term = "q.Items * 1000000 + " if owner == "ExplicitList" else ""
                methods[f"{kind}{owner}{case}"] = f"""var q = new {owner}();
        q.Seed = x; {setup_extra}q.Limit = {limit}; q.Fault = 0;
        int mcalls = 0;
        Func<int, bool> match = n => {{ {match} }};
        int result;
        try {{ result = {call}; }}
        catch (InvalidOperationException e) when (q.Closes == {expect_closed}) {{ result = e.Message.Length; }}
        catch (FormatException) when (q.Closes == {expect_closed}) {{ result = -71; }}
        catch (Exception) {{ return -73; }}
        return unchecked(result + {counts_term}{items_term}mcalls * 17 + q.Opens * 100 + q.Moves * 1000 + q.Reads * 10000 + q.Closes * 100000);"""
        # Null predicate check on user source (never calls GetEnumerator/Count/Item!)
        methods[f"{kind}NullPred"] = f"""var q = new ExplicitList();
        q.Seed = x; q.Reported = 1; q.Limit = 2;
        Func<int, bool> match = null;
        try {{ {call}; return -74; }}
        catch (ArgumentNullException e) {{ return e.ParamName == "predicate" && q.Counts == 0 && q.Items == 0 && q.Opens == 0 ? 19 : -75; }}"""

    # 5. Mixed: same ExplicitList instance called with BOTH Single() (IList path) and Single(pred) (enumerator path)
    methods["MixedListSingleAndPred"] = """var q = new ExplicitList();
        q.Seed = x; q.Reported = 1; q.Limit = 3;
        int a = q.Single();
        int mcalls = 0;
        int b = q.Single(n => ++mcalls == 2);
        return unchecked(a + b * 3 + q.Counts * 100 + q.Items * 1000 + q.Opens * 10000 + q.Moves * 100000 + q.Closes * 1000000);"""

    # 6. Mixed: same SeparateCollection called with Single() + Count() (only Count calls get_Count, Single enumerates!)
    # Use ExplicitList for Count()+Single()+Single(pred)
    methods["MixedListCountSinglePred"] = """var q = new ExplicitList();
        q.Seed = x; q.Reported = 1; q.Limit = 2;
        int c = q.Count();
        int a = q.Single();
        int b = q.SingleOrDefault(n => n == unchecked(x + 26), -5);
        return unchecked(c + a * 3 + b * 5 + q.Counts * 100 + q.Items * 1000 + q.Opens * 10000 + q.Closes * 100000);"""

    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    return "using System.Collections;\nusing System.Collections.Generic;\n" + text + USER_TYPES, names


def prepare(out):
    return compile_cases(out, source, "SingleUserSources")


def _kind_of(name):
    return max((k for k in ROOTS if name.startswith(k)), key=len)


LIST_COUNT = ("IL_0015", "0A000048", "0600A3F9")
LIST_ITEM = ("IL_0036", "0A00009C", "0600A417")
ENUM_OPEN = ("IL_003D", "0A000043", "0600A411")
ENUM_MOVE1 = ("IL_0044", "0A000026", "0600A147")
ENUM_READ = ("IL_005B", "0A000044", "0600A412")
ENUM_MOVE2 = ("IL_0063", "0A000026", "0600A147")
ENUM_CLOSE = ("IL_0078", "0A000027", "060015A4")


def validate(data, dispatch, managed, dll):
    require(not any(r[2] == "1002F" and r[3] in LEGACY_OPS for r in dispatch), "legacy Single dispatch")
    roots = [f for f in parse_events(managed) if isinstance(f, LinkedFrame) and f.row[5] == LINQ]
    singles = [f for f in roots if f.row[6] in ROOTS.values()]
    members = {f.row[4]: f.row[6] for f in singles}
    require(set(members.values()) == set(ROOTS.values()) and
            all(f.row[1] == dll and f.row[4].startswith("2B") for f in singles), "MethodSpec identity")
    entries = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    require(entries == [(f.row[0], f.row[2], f.row[3], f.row[4]) for f in singles], "Single entries")

    by_name = {}
    for f in singles:
        by_name.setdefault(f.row[0].removeprefix("SumCases::"), []).append(f)

    totals = Counter()
    for name in data:
        frames = by_name.get(name, [])
        if name.startswith("Mixed"):
            require(len(frames) == 2 * len(INPUTS), name + " mixed count")
            for i in range(len(INPUTS)):
                f1, f2 = frames[2 * i], frames[2 * i + 1]
                require(f1.row[6] == ROOTS["Single"] and f1.outcome == "return", name + " first call")
                require(f2.row[6] in (ROOTS["PredSingle"], ROOTS["PredExplicit"]) and f2.outcome == "return",
                        name + " second call")
                # First call uses IList get_Count + get_Item (no GetEnumerator).
                cbs1 = [e.row[7] for e in f1.events() if e.event == "callback"]
                require(cbs1 == ["ExplicitList::System.Collections.Generic.ICollection<System.Int32>.get_Count",
                                 "ExplicitList::System.Collections.Generic.IList<System.Int32>.get_Item"],
                        name + " IList path callbacks")
                # Second call uses GetEnumerator + MoveNext/Current/Dispose (no Count/Item).
                cbs2 = [e.row[7] for e in f2.events() if e.event == "callback"]
                require("ExplicitList::GetEnumerator" in cbs2 and "ListIter::Dispose" in cbs2 and
                        not any("get_Count" in c or "get_Item" in c for c in cbs2),
                        name + " predicate enumerator callbacks")
            totals["mixed"] += len(INPUTS)
            continue

        kind = _kind_of(name)
        is_pred = kind in PRED
        expected_calls = 2 * len(INPUTS) if name.endswith("Recover") else len(INPUTS)
        require(len(frames) == expected_calls, name + " frame count")

        for idx, frame in enumerate(frames):
            totals["entries"] += 1
            require(frame.row[6] == ROOTS[kind], name + " root token")
            helper = frame.children[0]
            expected_helper = ("IL_0004", "2B0000C7", LINQ, "06000105") if is_pred else (
                "IL_0003", "2B0000C6", LINQ, "06000104")
            require(isinstance(helper, LinkedFrame) and helper.row[3:7] == expected_helper, name + " helper")

            if name.endswith("NullPred"):
                child(helper, 0, "IL_000F", "06000555", LINQ, "06000555", True)
                require(not any(e.event == "callback" for e in frame.events()), name + " touched user source on null")
                totals["null_pred"] += 1
                continue

            if not is_pred and ("DirectList" in name or "ExplicitList" in name):
                owner = "DirectList" if "DirectList" in name else "ExplicitList"
                c_prefix = "System.Collections.Generic.ICollection<System.Int32>." if owner == "ExplicitList" else ""
                i_prefix = "System.Collections.Generic.IList<System.Int32>." if owner == "ExplicitList" else ""
                count_fault = name.endswith("CountFault") or (name.endswith("Recover") and idx % 2 == 0)
                item_fault = name.endswith("ItemFault")
                read_item = (not count_fault) and (name.endswith(("One", "ItemFault", "Recover")))
                many = name.endswith(("Two", "Neg"))
                empty = name.endswith("Empty")
                callback(helper, 0, LIST_COUNT, owner + "::" + c_prefix + "get_Count", dll, count_fault)
                if read_item:
                    callback(helper, 3, LIST_ITEM, owner + "::" + i_prefix + "get_Item", dll, item_fault)
                if many:
                    check_error(helper.children[-1], True, name)
                    totals["many_errors"] += 1
                if empty and kind == "Single":
                    check_error(frame.children[-1], False, name)
                    totals["empty_errors"] += 1
                require(not any(e.event == "callback" and "GetEnumerator" in e.row[7] for e in frame.events()),
                        name + " enumerated IList")
                totals["user_list"] += 1
                continue

            if not is_pred:
                owner = "SeparateCollection" if "Coll" in name else "SeparateCursor"
                it_cls = "CollIter" if owner == "SeparateCollection" else "CursorIter"
                require(not any(e.event == "callback" and "get_Count" in e.row[7] for e in frame.events()),
                        name + " called ICollection.Count in Single")
                case = name.split("Coll" if "Coll" in name else "Sep", 1)[1]
                steps = [(ENUM_OPEN, owner + "::GetEnumerator", case == "OpenFault")]
                if case != "OpenFault":
                    steps.append((ENUM_MOVE1, it_cls + "::MoveNext", False))
                    if case != "Empty":
                        steps.append((ENUM_READ, it_cls + "::get_Current", case == "ReadFault"))
                        if case != "ReadFault":
                            steps.append((ENUM_MOVE2, it_cls + "::MoveNext", case in ("MoveFault", "ReplaceFault")))
                    steps.append((ENUM_CLOSE, it_cls + "::Dispose", case in ("CloseFault", "ReplaceFault")))
                for i, (svc, target, failed) in enumerate(steps):
                    callback(helper, 3 * i, svc, target, dll, failed)
                if case == "Many":
                    check_error(helper.children[-1], True, name)
                    totals["many_errors"] += 1
                if case == "Empty" and kind == "Single":
                    check_error(frame.children[-1], False, name)
                    totals["empty_errors"] += 1
                totals["user_enum"] += 1
                continue

            # Predicate over user source
            child(helper, 0, "IL_0017", "2B000009", LINQ, "06000062")
            cbs = [e.row[7] for e in helper.events() if e.event == "callback"]
            require(not any("get_Count" in c or "get_Item" in c for c in cbs), name + " touched Count/Item")
            require(any(c.endswith("::GetEnumerator") for c in cbs) and any(c.endswith("::Dispose") for c in cbs),
                    name + " missing enum lifecycle")
            if name.endswith("Many"):
                exception_path(helper.children[-4], "IL_00A7", True, name)
                totals["many_errors"] += 1
            elif name.endswith("Miss") and kind == "PredSingle":
                exception_path(frame.children[-1], "IL_000C", False, name)
                totals["empty_errors"] += 1
            totals["user_pred"] += 1
    return dict(totals)


def refused_source():
    # 1. Unsealed IList<int>
    # 2. IList<int> with extra unknown interface IExtra
    # 3. IEnumerable<int> with unsealed iterator
    # 4. IList<int> without verified enumerator passed to predicate Single(pred)
    extra = r"""
interface IExtra {}
class UnsealedList : IList<int>
{
    public int Count => 1;
    public int this[int i] { get => 7; set => throw new NotSupportedException(); }
    public IEnumerator<int> GetEnumerator() => throw new NotSupportedException();
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool IsReadOnly => true;
    public void Add(int item) => throw new NotSupportedException();
    public void Clear() => throw new NotSupportedException();
    public bool Contains(int item) => throw new NotSupportedException();
    public void CopyTo(int[] a, int i) => throw new NotSupportedException();
    public bool Remove(int item) => throw new NotSupportedException();
    public int IndexOf(int item) => throw new NotSupportedException();
    public void Insert(int i, int item) => throw new NotSupportedException();
    public void RemoveAt(int i) => throw new NotSupportedException();
}
sealed class ExtraList : IList<int>, IExtra
{
    public int Count => 1;
    public int this[int i] { get => 7; set => throw new NotSupportedException(); }
    public IEnumerator<int> GetEnumerator() => throw new NotSupportedException();
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool IsReadOnly => true;
    public void Add(int item) => throw new NotSupportedException();
    public void Clear() => throw new NotSupportedException();
    public bool Contains(int item) => throw new NotSupportedException();
    public void CopyTo(int[] a, int i) => throw new NotSupportedException();
    public bool Remove(int item) => throw new NotSupportedException();
    public int IndexOf(int item) => throw new NotSupportedException();
    public void Insert(int i, int item) => throw new NotSupportedException();
    public void RemoveAt(int i) => throw new NotSupportedException();
}
sealed class NoEnumList : IList<int>
{
    public int Count => 1;
    public int this[int i] { get => 9; set => throw new NotSupportedException(); }
    public IEnumerator<int> GetEnumerator() => throw new NotSupportedException();
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool IsReadOnly => true;
    public void Add(int item) => throw new NotSupportedException();
    public void Clear() => throw new NotSupportedException();
    public bool Contains(int item) => throw new NotSupportedException();
    public void CopyTo(int[] a, int i) => throw new NotSupportedException();
    public bool Remove(int item) => throw new NotSupportedException();
    public int IndexOf(int item) => throw new NotSupportedException();
    public void Insert(int i, int item) => throw new NotSupportedException();
    public void RemoveAt(int i) => throw new NotSupportedException();
}
sealed class BadSep : IEnumerable<int>
{
    public IEnumerator<int> GetEnumerator() => new OpenIter();
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
}
class OpenIter : IEnumerator<int>
{
    int p;
    public bool MoveNext() => ++p <= 1;
    public int Current => 5;
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose() { }
}
"""
    methods = {
        "RefuseUnsealed": "return new UnsealedList().Single();",
        "RefuseExtra": "return new ExtraList().SingleOrDefault();",
        "RefuseOpenIter": "return new BadSep().Single();",
        "RefuseOpenIterPred": "return new BadSep().Single(n => n == 5);",
        "RefuseNoEnumPred": "try { return new NoEnumList().Single(n => true); } catch (NotSupportedException) { return 7; }",
    }
    code, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    return "using System.Collections;\nusing System.Collections.Generic;\n" + code + extra, names


def check(out, fx, hosts):
    images = dependencies(fx)
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    result, paths = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    stats = validate(data, *map(read_rows, paths), digest(dll))
    print("PASS Single user sources", len(data) * len(INPUTS), stats)

    # Refusal checks: unsealed, extra interface, unsealed iterator, non-enumerable list with predicate.
    rdll, rnames = compile_cases(out / "refused", refused_source, "SingleRefusedSources")
    rref = oracle(out / "refused", "reference", rdll, rnames, fx / "System.Linq.dll")
    rdata = {k: v for k, v in rref.items() if k not in PROBES}
    rres, rpaths = hosts_run(out / "refused/loaded", hosts, rdll, images, rdata)
    verify_host(rres, rdata, rdata)
    require(not any(map(read_rows, rpaths)), "refused user source executed")
    print("PASS Single user source refusals", len(rdata) * len(INPUTS))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
