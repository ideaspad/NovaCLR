"""Check ElementAt(Index) over a sealed cursor, including growth and exceptional cleanup."""
import argparse
from collections import Counter
from pathlib import Path

from element_at_index import ROOTS, check_linq_error, child, integer_call
from element_at_state import check_cursor
from linked_events import LinkedEvent, LinkedFrame, parse_events
from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


CURSOR = """
sealed class Cursor : IEnumerable<int>, IEnumerator<int>@COLLECTION@
{
    readonly int seed;@MEMBERS@
    public int Limit, Fault, Opens, Moves, Reads, Closes;
    public Cursor(int x) => seed = x;
    public IEnumerator<int> GetEnumerator()
    {
        ++Opens;
        if (Fault == 1) throw new FormatException();
        return this;
    }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool MoveNext()
    {
        ++Moves;
        if (Moves == 3 && (Fault == 2 || Fault == 5)) throw new FormatException();
        return Moves <= Limit;
    }
    public int Current
    {
        get
        {
            ++Reads;
            if (Reads == 6) GC.Collect();
            if (Reads == 4 && Fault == 3) throw new FormatException();
            return unchecked(seed + Moves * 41);
        }
    }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose()
    {
        ++Closes;
        if (Fault == 4 || Fault == 5) throw new ArgumentException();
    }
}
"""

# (length, distance from end, fault). A negative distance requests a forward Index.
CASES = {
    "Forward": (9, -2, 0), "Zero": (5, 0, 0), "Empty": (0, 1, 0), "One": (1, 1, 0),
    "Wrap": (13, 4, 0), "Grow": (13, 9, 0), "Exact": (9, 9, 0),
    "Short": (5, 6, 0), "Huge": (5, 2147483647, 0),
    "Open": (8, 2, 1), "Move": (8, 1, 2), "Read": (8, 2, 3),
    "Close": (7, 6, 4), "Replace": (8, 1, 5),
}


def source(counted=False):
    members = """
    public int Count => Limit;
    public object SyncRoot => this;
    public bool IsSynchronized => false;
    public void CopyTo(Array array, int index) => throw new NotSupportedException();"""
    cursor = CURSOR.replace("@COLLECTION@", ", ICollection" if counted else "")
    cursor = cursor.replace("@MEMBERS@", members if counted else "")
    methods = {}
    for key, member in (("At", "ElementAt"), ("Default", "ElementAtOrDefault")):
        for case, (length, distance, fault) in CASES.items():
            index = f"new Index({abs(distance)}, {str(distance >= 0).lower()})"
            methods[key + case] = f"""
    public static int {key + case}(int x)
    {{
        var cursor = new Cursor(x);
        cursor.Limit = {length};
        cursor.Fault = {fault};
        int result;
        try {{ result = cursor.{member}({index}); }}
        catch (ArgumentOutOfRangeException e) {{
            result = e.ParamName == "index" ? 541 + e.Message.Length : -410;
        }}
        catch (FormatException) when (cursor.Closes == 0) {{ result = -212; }}
        catch (ArgumentException) {{ result = -312; }}
        catch (Exception) {{ return -4321; }}
        return unchecked(result + 1000 * cursor.Opens + 10000 * cursor.Moves +
                         1000000 * cursor.Reads + 100000000 * cursor.Closes);
    }}"""
    text, names = caller(methods)
    return "using System.Collections;\nusing System.Collections.Generic;\n" + text + cursor, names


def prepare(out):
    return compile_cases(out, source, "ElementAtCursor")


SLOTS = {
    "open": ("0A000043", "0600A411", "GetEnumerator"),
    "move": ("0A000026", "0600A147", "MoveNext"),
    "read": ("0A000044", "0600A412", "get_Current"),
    "close": ("0A000027", "060015A4", "Dispose"),
}


def cursor_steps(length, distance, fault):
    if distance == 0:
        return
    yield "open", "0005", fault == 1
    if fault == 1:
        return
    yield "move", "000C", False
    if length:
        yield "new", "0013", False
        yield "read", "001B", False
        yield "push", "0020", True
        for i in range(2, length + 1):
            move_fault = fault in (2, 5) and i == 3
            yield "move", "0044", move_fault
            if move_fault:
                break
            yield "count", "0028", False
            if i > distance:
                yield "pop", "0031", False
            read_fault = fault == 3 and i == 4
            yield "read", "0039", read_fault
            if read_fault:
                break
            # The fixed cases cross the capacities 4 and 8 before cycling.
            yield "push", "003E", i <= distance and i in (5, 9)
        else:
            yield "move", "0044", False
            yield "count", "004C", False
            if length >= distance:
                yield "pop", "0056", False
    yield "close", "006A", fault in (4, 5)


def check_queue(frame, step, site, grow, totals):
    keys = {"new": ("0A0000A2", "0600A493"), "push": ("0A0000A3", "0600A49D"),
            "count": ("0A0000A4", "0600A496"), "pop": ("0A0000A5", "0600A4A1")}
    operand, token = keys[step]
    name = frame.row[0]
    require(isinstance(frame, LinkedFrame) and frame.row[3:7] == (site, operand, CORE, token)
            and frame.outcome == "return", name + " queue " + step)
    totals[step] += 1
    if step == "new":
        require(len(frame.children) == 2, name + " queue construction")
        child(frame, 0, "IL_0001", "060006ED", CORE, "060006ED")
        empty = child(frame, 1, "IL_0007", "2B0001A8", CORE, "060002BC")
        require(len(empty.children) == int(totals["new"] == 1), name + " shared Array.Empty<int>")
        if empty.children:
            child(empty, 0, "IL_0000", "0A00006D", CORE, "060002F9")
    elif step == "count":
        require(not frame.children, name + " queue count")
    elif step == "pop":
        require(len(frame.children) == 2, name + " dequeue dependencies")
        layout = frame.children[0]
        require(isinstance(layout, LinkedEvent) and layout.event == "service" and
                layout.row[3:7] == ("IL_0023", "2B0004B4", CORE, "06008134"), name + " layout query")
        child(frame, 1, "IL_0041", "0A002072", CORE, "0600A4A8")
    else:
        require(len(frame.children) == 1 + grow, name + " enqueue dependencies")
        child(frame, int(grow), "IL_0037", "0A002072", CORE, "0600A4A8")
        if grow:
            growth = child(frame, 0, "IL_0019", "0A002071", CORE, "0600A4AD")
            require(len(growth.children) == 2, name + " growth dependencies")
            child(growth, 0, "IL_0026", "06000667", CORE, "06000667")
            capacity = child(growth, 1, "IL_0034", "0A002077", CORE, "0600A4A7")
            totals["grows"] += 1
            copies = () if site == "IL_0020" else ("IL_0056", "IL_0078")
            require(len(capacity.children) == len(copies), name + " copy count")
            for j, offset in enumerate(copies):
                copy = child(capacity, j, offset, "0600027F", CORE, "0600027F")
                require(any(isinstance(c, LinkedFrame) and c.row[3:7] ==
                            ("IL_00A2", "06001EAB", CORE, "06001EAB") and c.outcome == "return"
                            for c in copy.children), name + " array copy path")
                totals["copies"] += 1


def check_tail(frame, default, case, dll, totals):
    length, distance, fault = CASES[case]
    name = frame.row[0]
    missing = not default and not fault and (distance == 0 or distance > length)
    require(frame.outcome == ("unwind" if fault or missing else "return") and
            len(frame.children) == 4 + missing, name + " tail wrapper")
    child(frame, 0, "IL_000C", "0A00009E", CORE, "060015AF")
    probe = child(frame, 1, "IL_0024", "2B00003A", LINQ, "0600004C")
    require(not probe.children, name + " count must not enumerate or fetch a count")
    child(frame, 2, "IL_003E", "0A00009F", CORE, "060015AE")
    lookup = child(frame, 3, "IL_0045", "2B00003B", LINQ, "0600005C", bool(fault))
    if missing:
        check_linq_error(child(frame, 4, "IL_004D", "06000556", LINQ, "06000556", True))
    events = iter(lookup.children)
    for step, offset, flag in cursor_steps(length, distance, fault):
        site = "IL_" + offset
        entry = next(events)
        if step not in SLOTS:
            check_queue(entry, step, site, flag, totals)
            continue
        operand, token, member = SLOTS[step]
        start, close = next(events), next(events)
        require(all(isinstance(c, LinkedEvent) for c in (entry, start, close)) and
                entry.event == "service" and entry.row[3:7] == (site, operand, CORE, token) and
                start.event == "callback" and start.row[1:5] == entry.row[1:5] and start.row[5] == dll and
                start.row[7] == "Cursor::" + member and start.row == close.row and
                close.event == ("callback-unwind" if flag else "callback-return"), name + " cursor " + step)
        totals[step] += 1
    require(next(events, None) is None, name + " extra cursor operations")


def cursor_frames(data, dispatch, managed, dll):
    require(not any(r[2] == "1002F" for r in dispatch), "legacy sequence dispatch")
    roots = list(parse_events(managed))
    require(all(isinstance(f, LinkedFrame) and (f.row[5] == LINQ or
                (f.row[5] == CORE and f.row[6] in ("06000989", "060009E2"))) for f in roots),
            "unexpected helper outside index lookup")
    frames = [f for f in roots if f.row[5] == LINQ]
    require(len(frames) == len(data) * len(INPUTS) and all(isinstance(f, LinkedFrame) and
            f.row[1] == dll and f.row[5] == LINQ and f.row[4].startswith("2B") for f in frames),
            "missing or unexpected cursor calls")
    members = {f.row[4] for f in frames}
    calls = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in dispatch if r[0].startswith("System.Linq.Enumerable::ElementAt")
             and r[2] in ("20000", "20001")]
    require(len(members) == 2 and calls == [(f.row[0], f.row[2], f.row[3], f.row[4]) for f in frames],
            "ElementAt cursor entry")
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in frames], "ElementAt cursor exits")
    return frames


def validate(data, dispatch, managed, dll):
    pending = iter(cursor_frames(data, dispatch, managed, dll))
    totals = Counter()
    for name in data:
        default = name.startswith("Default")
        case = name.removeprefix("Default" if default else "At")
        for _ in INPUTS:
            frame = next(pending)
            require(frame.row[0] == "SumCases::" + name and frame.row[6] == ROOTS[default][1],
                    name + " Index overload")
            if case == "Forward":
                raw = integer_call(frame, default, True, False, False)
                totals["forward_callbacks"] += check_cursor(raw, default, "Third", dll)
            else:
                check_tail(frame, default, case, dll, totals)
    return dict(totals)


def check_counted(out, fx, hosts):
    # The cursor also implements ICollection. Its Count getter would run
    # before any enumeration, so a plain-cursor plan cannot accept it.
    dll, names = compile_cases(out, lambda: source(counted=True), "ElementAtCounted")
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: reference[k] for k in ("AtWrap", "AtGrow", "DefaultShort", "DefaultOne")}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data, data)
    require(not any(map(read_rows, paths)), "counted cursor executed as a plain cursor")
    print("PASS unsupported counted cursor refused", len(data) * len(INPUTS))


def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data)
    print("PASS cursor index", len(data) * len(INPUTS), validate(data, *map(read_rows, paths), digest(dll)))
    check_counted(out / "counted", fx, hosts)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("runtime", "hosts", "out"):
        parser.add_argument("--" + argument, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
