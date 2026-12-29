"""Check original ElementAt IL against managed IList<int> accessors and exceptions."""
import argparse
from collections import Counter
from pathlib import Path

from element_at_collection import check_count, check_list_body
from element_at_index import ROOTS, child, integer_call, terminal_frames
from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


# Concrete owner, overload, offset, Count on first and later reads, throw location.
# Throw locations 1 and 2 are Count calls, 3 is the indexer.
CASES = {
    "Raw": ("Direct", "raw", "x", 4, 4, 0),
    "RawNegative": ("Explicit", "raw", -1, 4, 4, 3),
    "RawFault": ("Explicit", "raw", 1, 4, 4, 1),
    "Head": ("Explicit", "head", 2, 3, 3, 0),
    "HeadFault": ("Direct", "head", 0, 1, 1, 3),
    "Tail": ("Direct", "tail", 1, 4, 4, 0),
    "Middle": ("Explicit", "tail", 3, 6, 6, 0),
    "Zero": ("Explicit", "tail", 0, 5, 5, 0),
    "Before": ("Direct", "tail", 6, 5, 5, 0),
    "Empty": ("Direct", "tail", 1, 0, 0, 0),
    "Wrap": ("Explicit", "tail", 1, -2147483648, -1, 0),
    "Shrink": ("Direct", "tail", 1, 5, 1, 0),
    "Grow": ("Explicit", "tail", 0, 4, 5, 0),
    "FirstFault": ("Direct", "tail", 2, 5, 5, 1),
    "SecondFault": ("Explicit", "tail", 2, 5, 5, 2),
    "ItemFault": ("Explicit", "tail", 2, 5, 5, 3),
}


LIST = """
sealed class @OWNER@ : IList<int>
{
    public int Seed, First, Later, Fault, Counts, Items, Opens;
    @PROPERTIES@
    {
        get
        {
            ++Counts;
            GC.Collect();
            if (Fault == Counts) throw new FormatException();
            return Counts == 1 ? First : Later;
        }
    }
    @INDEXER@
    {
        get
        {
            ++Items;
            GC.Collect();
            if (Fault == 3) throw new ArgumentException();
            return unchecked(Seed - 97 * index + 37 * Counts);
        }
        set => throw new NotSupportedException();
    }
    public int this[long index] => -901;
    public IEnumerator<int> GetEnumerator()
    {
        ++Opens;
        throw new NotSupportedException();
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
"""


def user_list(owner):
    properties = "public int Count"
    indexer = "public int this[int index]"
    if owner == "Explicit":
        properties = """public int Count => -902;
    public int this[int index] => -903;
    int ICollection<int>.Count"""
        indexer = "int IList<int>.this[int index]"
    return LIST.replace("@OWNER@", owner).replace("@PROPERTIES@", properties).replace("@INDEXER@", indexer)


def source():
    methods = {}
    for prefix, member in (("At", "ElementAt"), ("Default", "ElementAtOrDefault")):
        for name, (owner, overload, offset, first, later, fault) in CASES.items():
            index = str(offset) if overload == "raw" else f"new Index({offset}, {str(overload == 'tail').lower()})"
            methods[prefix + name] = f"""
    public static int {prefix + name}(int x)
    {{
        var q = new {owner}();
        q.Seed = x;
        q.Fault = {fault};
        q.First = {first};
        q.Later = {later};
        int result;
        try {{ result = q.{member}({index}); }}
        catch (FormatException) when (q.Items == 0) {{ result = -41; }}
        catch (ArgumentException) when (q.Items == 1) {{ result = -42; }}
        catch (Exception) {{ return -43; }}
        return unchecked(result + q.Counts * 100000 + q.Items * 10000000 + q.Opens * 100000000);
    }}"""
    text, names = caller(methods)
    text += user_list("Direct") + user_list("Explicit")
    return "using System.Collections;\nusing System.Collections.Generic;\n" + text, names


def prepare(out):
    return compile_cases(out, source, "ElementAtUserListSlots")


def check_call(frame, owner, default, overload, offset, first, later, fault, dll, totals):
    name = frame.row[0]
    tail = overload == "tail"
    if tail:
        totals["probe"] += 1
        check_count(frame, owner, fault == 1, dll)
        if fault == 1:
            require(frame.outcome == "unwind" and len(frame.children) == 2 and
                    not child(frame, 0, "IL_000C", "0A00009E", CORE, "060015AF").children,
                    name + " continued after failed Count")
            totals["count_unwind"] += 1
            return
    # The reference IL uses unchecked subtraction, then unsigned comparison
    # in the defaulting overload. ElementAt passes any signed index through.
    index = (first - offset) % 2**32 if tail else offset % 2**32
    size = (later if tail else first) % 2**32
    count_fault = default and fault == 1 + tail
    read = not default or (not count_fault and index < size)
    item_fault = read and fault == 3
    body = integer_call(frame, default, overload != "raw", tail, count_fault or item_fault)
    check_list_body(body, default, owner, dll, read, count_fault, item_fault)
    totals["bounds"] += default
    totals["items"] += read
    totals["count_unwind"] += count_fault
    totals["item_unwind"] += item_fault


def validate(data, dispatch, managed, dll):
    require(not any(r[2] == "1002F" for r in dispatch), "legacy sequence dispatch")
    frames = terminal_frames(dispatch, managed, dll)
    require(len(frames) == len(data) * len(INPUTS), "missing user list lookup")
    require(not any(r[7].endswith("::GetEnumerator") for r in managed), "user list enumerated")
    pending = iter(frames)
    totals = Counter()
    for name in data:
        default = name.startswith("Default")
        case = name.removeprefix("Default" if default else "At")
        owner, overload, offset, first, later, fault = CASES[case]
        for x in INPUTS:
            frame = next(pending)
            require(frame.row[0] == "SumCases::" + name and frame.row[6] == ROOTS[default][overload != "raw"],
                    name + " wrong caller or overload")
            check_call(frame, owner, default, overload, x if offset == "x" else offset, first, later,
                       fault, dll, totals)
    return dict(totals)


def unsupported():
    text, names = source()
    text = text.replace("class Direct : IList<int>", "class Direct : IList<int>, IUnknownFace")
    text = text.replace("sealed class Explicit", "class Explicit")
    return text + "\ninterface IUnknownFace {}\n", names


def check_rejected(out, fx, hosts):
    dll, names = compile_cases(out, unsupported, "ElementAtUnverifiedList")
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: reference[k] for k in ("AtRaw", "AtMiddle", "DefaultRawFault", "DefaultTail")}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data, data)
    require(not any(map(read_rows, paths)), "unverified list dispatch")
    print("PASS extra interface and unsealed list refused", len(data) * len(INPUTS))


def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data)
    print("PASS user list slots", len(data) * len(INPUTS), validate(data, *map(read_rows, paths), digest(dll)))
    check_rejected(out / "unsupported", fx, hosts)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("runtime", "hosts", "out"):
        parser.add_argument("--" + argument, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
