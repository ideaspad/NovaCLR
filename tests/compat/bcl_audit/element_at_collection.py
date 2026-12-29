"""Trace ElementAt(Index) and ElementAtOrDefault(Index) over user ICollection<int>."""
import argparse
from collections import Counter
from pathlib import Path

from element_at_cursor import cursor_frames
from element_at_index import ROOTS, check_linq_error, child, integer_call
from element_at_state import SERVICES
from linked_events import LinkedEvent
from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


COLLECTION = """
sealed class @SOURCE@ : ICollection<int>@FACES@
{
    public int Value, Actual, Reported, Fault;
    public int Counts, Opens, Moves, Reads, Closes;

    @COUNT@
    {
        get
        {
            ++Counts;
            GC.Collect();
            if (Fault == 1) throw new FormatException();
            return Reported;
        }
    }
    public bool IsReadOnly => true;
    public void Add(int item) => throw new NotSupportedException();
    public void Clear() => throw new NotSupportedException();
    public bool Contains(int item) => throw new NotSupportedException();
    public void CopyTo(int[] array, int index) => throw new NotSupportedException();
    public bool Remove(int item) => throw new NotSupportedException();
    public IEnumerator<int> GetEnumerator()
    {
        ++Opens;
        return @OPEN@;
    }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    @CURSOR@
}
"""

CURSOR = """
    public bool MoveNext()
    {
        ++owner.Moves;
        if (owner.Fault == 2 && owner.Moves == 2) throw new FormatException();
        return owner.Moves <= owner.Actual;
    }
    public int Current
    {
        get
        {
            ++owner.Reads;
            GC.Collect();
            if (owner.Fault == 3) throw new FormatException();
            return unchecked(owner.Value - owner.Moves * 97);
        }
    }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose()
    {
        ++owner.Closes;
        if (owner.Fault == 4) throw new ArgumentException();
    }
"""

ITERATOR = """
sealed class Iterator : IEnumerator<int>
{
    readonly Separate owner;
    public Iterator(Separate source) => owner = source;
    @CURSOR@
}
"""

# Concrete receiver, actual length, reported Count, signed index, callback fault.
# A negative index here denotes a forward Index whose value is its magnitude.
CASES = {
    "First": ("Combined", 5, 5, 5, 0), "Tail": ("Separate", 5, 5, 1, 0),
    "Middle": ("Explicit", 7, 7, 4, 0), "Forward": ("Separate", 7, 7, -2, 1),
    "Zero": ("Combined", 4, 4, 0, 0), "Empty": ("Separate", 0, 0, 1, 0),
    "Before": ("Explicit", 6, 6, 7, 0), "Huge": ("Combined", 4, 4, 2147483647, 0),
    "Short": ("Separate", 2, 5, 2, 0), "Changed": ("Combined", 5, 2, 1, 0),
    "Wrap": ("Combined", 2, -2147483648, 1, 0), "CountFault": ("Explicit", 5, 5, 2, 1),
    "MoveFault": ("Separate", 5, 5, 2, 2), "ReadFault": ("Combined", 5, 5, 2, 3),
    "CloseFault": ("Separate", 5, 5, 2, 4),
}


def collection(kind):
    separate = kind == "Separate"
    count = ("public int Count => -1;\n    int ICollection<int>.Count" if kind == "Explicit"
             else "public int Count")
    text = COLLECTION.replace("@SOURCE@", kind).replace("@COUNT@", count)
    text = text.replace("@FACES@", "" if separate else ", IEnumerator<int>")
    text = text.replace("@OPEN@", "new Iterator(this)" if separate else "this")
    text = text.replace("@CURSOR@", "" if separate else CURSOR.replace("owner.", ""))
    return text + (ITERATOR.replace("@CURSOR@", CURSOR) if separate else "")


def source():
    methods = {}
    for prefix, member in (("At", "ElementAt"), ("Default", "ElementAtOrDefault")):
        for case, (kind, actual, count, offset, fault) in CASES.items():
            index = f"new Index({abs(offset)}, {str(offset >= 0).lower()})"
            methods[prefix + case] = f"""
    public static int {prefix + case}(int x)
    {{
        var q = new {kind}();
        q.Value = x;
        q.Actual = {actual};
        q.Reported = {count};
        q.Fault = {fault};
        int result;
        try {{ result = q.{member}({index}); }}
        catch (ArgumentOutOfRangeException e) {{
            result = e.ParamName == "index" ? 301 + e.Message.Length : -351;
        }}
        catch (FormatException) when (q.Closes == 0) {{ result = -52; }}
        catch (ArgumentException) {{ result = -62; }}
        catch (Exception) {{ return -72; }}
        return unchecked(result + 1000 * q.Counts + 10000 * q.Opens + 100000 * q.Moves +
                         10000000 * q.Reads + 100000000 * q.Closes);
    }}"""
    text, names = caller(methods)
    classes = "".join(collection(k) for k in ("Combined", "Separate", "Explicit"))
    return "using System.Collections;\nusing System.Collections.Generic;\n" + text + classes, names


def prepare(out):
    return compile_cases(out, source, "ElementAtCollection")
def callback(frame, i, service, target, dll, fault):
    site, operand, token = service
    action, start, close = frame.children[i:i + 3]
    require(all(isinstance(r, LinkedEvent) for r in (action, start, close)) and
            action.event == "service" and action.row[3:7] == (site, operand, CORE, token) and
            start.event == "callback" and start.row[1:5] == action.row[1:5] and
            start.row[5] == dll and start.row[7] == target and close.row == start.row and
            close.event == ("callback-unwind" if fault else "callback-return"), frame.row[0] + " " + target)


def check_count(frame, kind, fault, dll):
    probe = child(frame, 1, "IL_0024", "2B00003A", LINQ, "0600004C", fault)
    require(len(probe.children) == 3, frame.row[0] + " expected one Count getter")
    prefix = "System.Collections.Generic.ICollection<System.Int32>." if kind == "Explicit" else ""
    callback(probe, 0, ("IL_0016", "0A000048", "0600A3F9"), kind + "::" + prefix + "get_Count", dll, fault)


def check_lookup(frame, default, case, dll, totals):
    kind, actual, count, offset, fault = CASES[case]
    name = frame.row[0]
    tail = offset >= 0
    if tail:
        check_count(frame, kind, fault == 1, dll)
        totals["count"] += 1
        if fault == 1:
            require(frame.outcome == "unwind" and len(frame.children) == 2 and
                    not child(frame, 0, "IL_000C", "0A00009E", CORE, "060015AF").children,
                    name + " expected unwind before index subtraction")
            return
    index = (count - offset + 2**31) % 2**32 - 2**31 if tail else -offset
    hit = 0 <= index < actual
    missing = not hit and not default
    failed = fault in (2, 3, 4)
    body = integer_call(frame, default, True, tail, missing or failed)
    require(len(body.children) == 1 + missing, name + " unexpected integer overload work")
    if missing:
        check_linq_error(child(body, 1, "IL_003E", "06000556", LINQ, "06000556", True))
    if default:
        body = child(body, 0, "IL_000E", "2B00003C", LINQ, "0600005A", failed)
        require(len(body.children) == 1, name + " expected non-list lookup")
    lookup = child(body, 0, "IL_0039" if default else "IL_002A", "2B000038", LINQ, "0600005B", failed)
    steps = []
    if index >= 0:
        steps.append(("GetEnumerator", kind, False))
        iterator = "Iterator" if kind == "Separate" else kind
        for i in range(min(index + 1, actual + 1)):
            steps.append(("MoveNext", iterator, fault == 2 and i == 1))
            if steps[-1][2]:
                break
        if hit and fault != 2:
            steps.append(("get_Current", iterator, fault == 3))
        steps.append(("Dispose", iterator, fault == 4))
    require(len(lookup.children) == 3 * len(steps), name + " unexpected cursor work")
    for i, (step, owner, raised) in enumerate(steps):
        callback(lookup, 3 * i, SERVICES[step], owner + "::" + step, dll, raised)
        totals[step] += 1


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
            check_lookup(frame, default, case, dll, totals)
    return dict(totals)


def listed_source():
    text, names = source()
    # IList<int> must use its indexer, so the collection-only path cannot accept it.
    text = text.replace("Combined : ICollection<int>", "Combined : IList<int>")
    text = text.replace("public int Value, Actual, Reported, Fault;", """
    public int this[int i] { get => -77; set => throw new NotSupportedException(); }
    public int IndexOf(int value) => throw new NotSupportedException();
    public void Insert(int i, int value) => throw new NotSupportedException();
    public void RemoveAt(int i) => throw new NotSupportedException();
    public int Value, Actual, Reported, Fault;""", 1)
    return text, names


def check_list_body(body, default, owner, dll, read, count_fault=False, item_fault=False):
    name = body.row[0]
    if default:
        require(len(body.children) == 1, name + " expected only TryGetElementAt")
        body = child(body, 0, "IL_000E", "2B00003C", LINQ, "0600005A", count_fault or item_fault)
    require(len(body.children) == 3 * (default + read), name + " list slot count")
    if default:
        prefix = "System.Collections.Generic.ICollection<System.Int32>." if owner == "Explicit" else ""
        callback(body, 0, ("IL_000D", "0A000048", "0600A3F9"), owner + "::" + prefix + "get_Count",
                 dll, count_fault)
    if read:
        prefix = "System.Collections.Generic.IList<System.Int32>." if owner == "Explicit" else ""
        service = ("IL_0026" if default else "IL_0016", "0A00009C", "0600A417")
        callback(body, 3 if default else 0, service, owner + "::" + prefix + "get_Item", dll, item_fault)


def check_list(out, fx, hosts):
    dll, names = compile_cases(out, listed_source, "ElementAtUserList")
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: reference[k] for k in ("AtFirst", "AtZero", "DefaultChanged", "DefaultHuge")}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data)
    image = digest(dll)
    pending = iter(cursor_frames(data, *map(read_rows, paths), image))
    for name in data:
        default = name.startswith("Default")
        for _ in INPUTS:
            frame = next(pending)
            require(frame.row[0] == "SumCases::" + name, name + " wrong caller")
            check_count(frame, "Combined", False, image)
            body = integer_call(frame, default, True, True, False)
            check_list_body(body, default, "Combined", image, name != "DefaultHuge")
    print("PASS user list with combined enumerator", len(data) * len(INPUTS))


def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data)
    print("PASS collection index", len(data) * len(INPUTS), validate(data, *map(read_rows, paths), digest(dll)))
    check_list(out / "user_list", fx, hosts)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("runtime", "hosts", "out"):
        parser.add_argument("--" + argument, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
