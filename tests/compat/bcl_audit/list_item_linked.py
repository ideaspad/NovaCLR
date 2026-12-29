"""Compare the closed List<Int32> indexer and its exception helpers on both hosts."""
import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add import COLLECTIONS
from list_add_linked import ADD, LIST, check_add, reference
from migration import require

CS = r"""
using System;
using System.Collections.Generic;
public static class Entry {
    public static int Read(int x) {
        var list = new List<int>(3);
        list.Add(x);
        list.Add(~x);
        try { return list[x]; }
        catch (ArgumentOutOfRangeException) { return 83; }
    }
    public static int Catch(int x) {
        var list = new List<int>(4);
        try { return list[x]; }
        catch (ArgumentOutOfRangeException) { return 97; }
    }
    public static int Details(int x) {
        var list = new List<int>();
        try { return list[x]; }
        catch (ArgumentOutOfRangeException e) {
            return e.ParamName == "index" ? e.Message.Length : -1;
        }
    }
    public static int Fault(int x) {
        var list = new List<int>();
        return list[x];
    }
    public static int Missing(int x) {
        List<int> list = null;
        try { return list[x]; }
        catch (NullReferenceException) { return 101; }
    }
    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] { Read, Catch, Details, Fault, Missing }) {
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, x => {
                try { return run(x); }
                catch (ArgumentOutOfRangeException) when (run == Fault) { return 0; }
            })));
        }
    }
}
"""
NAMES = ("Read", "Catch", "Details", "Fault", "Missing")
ITEM = LIST + "get_Item"
THROW = "System.ThrowHelper::"
SR = "System.SR::"
INVALID = [
    ("06002452", THROW + "ThrowArgumentOutOfRange_IndexMustBeLessException", "enter"),
    ("060024B3", THROW + "GetArgumentOutOfRangeException", "enter"),
    ("060024BD", THROW + "GetArgumentName", "enter"),
    ("060024BD", THROW + "GetArgumentName", "return"),
    ("060024BE", THROW + "GetResourceString", "enter"),
    ("06002151", SR + "get_ArgumentOutOfRange_IndexMustBeLess", "enter"),
    ("06001F56", SR + "GetResourceString", "service"),
    ("06002151", SR + "get_ArgumentOutOfRange_IndexMustBeLess", "return"),
    ("060024BE", THROW + "GetResourceString", "return"),
    ("06000CA0", "System.ArgumentOutOfRangeException::.ctor", "service"),
    ("060024B3", THROW + "GetArgumentOutOfRangeException", "return"),
    ("06002452", THROW + "ThrowArgumentOutOfRange_IndexMustBeLessException", "throw"),
    ("06002452", THROW + "ThrowArgumentOutOfRange_IndexMustBeLessException", "unwind"),
]


def replay(hosts, fx, out, caller, group, oracle, linked):
    names = NAMES if linked else ("Read", "Catch", "Missing")
    values, trace, frames = capture(hosts, fx, out, caller, group, names, oracle)
    for name in names:
        for x, y in zip(INPUTS, oracle[name], strict=True):
            want = (-2147483648, 6) if name == "Fault" else (y, 0)
            require(values[name, x] == want, f"{group} {name} {x} got {values[name, x]} vs {want}")
    native = sum(row[2:4] == ["100B8", "00000009"] for row in trace)
    if not linked:
        require(native == 10 and all(f.row[7] == ADD for f in frames), "missing native fallback")
        return
    require(not native, "native item replay")
    log = (out / (group + ".priority_plain.log")).read_text(encoding="utf-8")
    require(log.count("origin=0x06002452 IL_0008") == 5, "missing physical ThrowHelper origin")
    require(Counter(row[2] for row in trace if row[3] == "0600A44B") ==
            Counter({"20000": 2, "20001": 18}), "wrong dispatch counts")
    expected = []
    for name in names:
        for x in INPUTS:
            if name == "Read":
                expected.extend([(name, ADD, False)] * 2)
            if name != "Missing":
                expected.append((name, ITEM, name != "Read" or x not in (0, 1)))
            if name == "Details":
                expected.append((name, "System.String::op_Equality", False))
                expected.append((name, "System.String::get_Length", False))
    for frame, (name, target, thrown) in zip(frames, expected, strict=True):
        require(frame.row[0] == "Entry::" + name and frame.row[1] == digest(caller) and
                frame.row[4].startswith("0A") and frame.row[7] == target, "source identity")
        if target == ADD:
            check_add(frame, digest(caller), "fast")
            continue
        if target == "System.String::op_Equality":
            # Details checks ParamName against the literal "index". Keep
            # the real equality call and its content comparison in order.
            path = [(event.row[2], event.row[3], event.row[6]) for event in frame.events()
                    if event.event == "enter" and event.row[6] in ("06000987", "0600096D", "06001E9E")]
            require(frame.outcome == "return" and frame.row[3:7] == ("IL_001C", "0A000012", CORE, "06000989") and
                    all(e.row[5] == CORE for e in frame.events()) and
                    path == [("06000989", "IL_0002", "06000987"), ("06000987", "IL_001E", "0600096D"),
                             ("0600096D", "IL_0015", "06001E9E")], "unexpected parameter equality path")
            continue
        if target == "System.String::get_Length":
            require(not frame.children and frame.outcome == "return" and frame.row[5:7] == (CORE, "060009E2"),
                    "unexpected string length path")
            continue
        want = [("0600A44B", ITEM, "enter")]
        if thrown:
            want.extend(INVALID)
        want.append(("0600A44B", ITEM, "unwind" if thrown else "return"))
        events = list(frame.events())
        require(all(event.row[5] == CORE for event in events), "foreign helper")
        require([(e.row[6], e.row[7], e.event) for e in events] == want, "wrong helper path")


def verify(hosts, runtime, out, baseline, ablated):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in fx), "unexpected framework")
    caller, oracle = reference(out, "ListItems", CS, NAMES)
    if baseline:
        replay(baseline, fx, out, caller, "before", oracle, False)
    for missing in ("System.Collections.dll", "System.Private.CoreLib.dll", "System.Runtime.dll"):
        replay(hosts, [p for p in fx if p.name != missing], out, caller, "without-" + missing, oracle, False)
    for group, images in (("forward", fx), ("reverse", fx[::-1])):
        replay(hosts, images, out, caller, group, oracle, True)
    if ablated:
        replay(ablated, fx, out, caller, "ablated", oracle, True)
        for suffix in (".dispatch.tsv", ".managed.tsv", ".priority_plain.log", ".bcl_audit_host.log"):
            require((out / ("forward" + suffix)).read_bytes() == (out / ("ablated" + suffix)).read_bytes(),
                    "removing native Item changed " + suffix)
    print("PASS both hosts, two orders, three dependency omissions, caught and unhandled range errors")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--ablated", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.baseline, args.ablated)
