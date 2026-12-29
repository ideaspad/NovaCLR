"""Compare three List<Int32> mutation paths against .NET and verify their physical calls.

Run with --runtime FX --hosts DIR --out NEW. Optionally use --baseline DIR for
a host pair with managed get_Item and native writers, and --ablated DIR for
the new pair with only the three direct List<int> writer registrations removed.
Fault rows intentionally return 6 and no-writer negative controls return 5.
"""
import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add import COLLECTIONS
from list_add_linked import ADD, LIST, check_add, reference, run
from list_item_linked import INVALID, ITEM
from list_value_cursor import checked_cursors
from migration import require


CS = r"""
using System;
using System.Collections.Generic;

public static class Entry {
    public static int Set(int x) {
        var a = new List<int>(4);
        a.Add(x); a.Add(~x);
        var e = a.GetEnumerator();
        e.MoveNext();
        a[1] = x;
        try { e.MoveNext(); return -2; }
        catch (InvalidOperationException) { return a[1]; }
    }
    public static int Remove(int x) {
        var a = new List<int>(4);
        a.Add(x); a.Add(11); a.Add(~x); a.Add(x + 7);
        a.RemoveAt(1);
        return a[1] ^ a[2];
    }
    public static int Single(int x) {
        var a = new List<int>(2);
        a.Add(x); a.Add(~x);
        var e = a.GetEnumerator();
        a.RemoveAt(0);
        try { e.MoveNext(); return -1; }
        catch (InvalidOperationException) { return a[0]; }
    }
    public static int Tail(int x) {
        var a = new List<int>(2);
        a.Add(x); a.Add(~x);
        a.RemoveAt(1);
        return a[0];
    }
    public static int Clear(int x) {
        var a = new List<int>(2);
        a.Add(x); a.Clear();
        var e = a.GetEnumerator();
        a.Clear();
        try { e.MoveNext(); return -2; }
        catch (InvalidOperationException) { a.Add(~x); return a[0]; }
    }
    public static int Invalid(int x) {
        var a = new List<int>(2);
        var e = a.GetEnumerator();
        try { a[x] = 3; return -1; }
        catch (ArgumentOutOfRangeException) {}
        try { a.RemoveAt(x); return -2; }
        catch (ArgumentOutOfRangeException) { return e.MoveNext() ? -3 : 109; }
    }
    public static int Missing(int x) {
        List<int> a = null;
        try { a.Clear(); return -1; } catch (NullReferenceException) {}
        try { a[x] = 1; return -2; } catch (NullReferenceException) {}
        try { a.RemoveAt(x); return -3; } catch (NullReferenceException) { return 113; }
    }
    public static int SetDetails(int x) {
        var a = new List<int>();
        try { a[x] = 123; return -1; }
        catch (ArgumentOutOfRangeException e) {
            return e.ParamName == "index" ? e.Message.Length : -2;
        }
    }
    public static int RemoveDetails(int x) {
        var a = new List<int>();
        try { a.RemoveAt(x); return -1; }
        catch (ArgumentOutOfRangeException e) {
            return e.ParamName == "index" ? e.Message.Length : -2;
        }
    }
    public static int SetFault(int x) {
        var a = new List<int>();
        a[x] = 9;
        return -1;
    }
    public static int RemoveFault(int x) {
        var a = new List<int>();
        a.RemoveAt(x);
        return -1;
    }
    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] {
            Set, Remove, Single, Tail, Clear, Invalid, Missing, SetDetails, RemoveDetails, SetFault, RemoveFault
        }) {
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, x => {
                try { return run(x); }
                catch (ArgumentOutOfRangeException e) when (e.ParamName == "index" &&
                    (run == SetFault || run == RemoveFault)) { return 0; }
            })));
        }
    }
}
"""
NAMES = ("Set", "Remove", "Single", "Tail", "Clear", "Invalid", "Missing")
FAULTS = ("SetDetails", "RemoveDetails", "SetFault", "RemoveFault")
SET = LIST + "set_Item"
REMOVE = LIST + "RemoveAt"
CLEAR = LIST + "Clear"
QUERY = "System.Runtime.CompilerServices.RuntimeHelpers::IsReferenceOrContainsReferences"
TOKENS = {SET: "0600A44C", REMOVE: "0600A481", CLEAR: "0600A458", ITEM: "0600A44B"}
PATHS = {"Set": "AASI", "Remove": "AAAARII", "Single": "AAUI", "Tail": "AATI", "Clear": "ACCAI",
         "Invalid": "XY", "Missing": ""}
TARGETS = {"A": ADD, "S": SET, "I": ITEM, "R": REMOVE, "T": REMOVE, "U": REMOVE, "C": CLEAR, "X": SET, "Y": REMOVE}


def check_copy(events, single):
    # The locked Windows 10.0.14 implementation has two distinct reachable
    # Memmove tails. Assert actual MethodDefs, original sites and MethodSpecs
    # in both. The managed Buffer wrapper and its QCall share a display name.
    want = []

    def edge(caller, il, target, event="service", operand=None):
        want.append((f"06{caller:06X}", f"IL_{il:04X}",
                     f"2B{operand:06X}" if operand else f"06{target:06X}", f"06{target:06X}", event))

    def pair(caller, il, target):
        edge(caller, il, target, "enter")
        edge(caller, il, target, "return")

    copy, length, move, pin = 0x027F, 0x0269, 0x1EAB, 0x0369
    edge(0xA481, 0x3D, copy, "enter")
    edge(copy, 0x0D, 0x811B)
    edge(copy, 0x15, 0x811B)
    pair(copy, 0x1A, 0x8147)
    pair(copy, 0x25, 0x8149)
    for il in (0x3F, 0x4C):
        edge(copy, il, length, "enter")
        edge(length, 1, 0x8361, operand=0x2D)
        edge(copy, il, length, "return")
    for start, end in ((0x62, 0x70), (0x77, 0x85)):
        edge(copy, start, 0x8361, operand=0x2D)
        edge(copy, end, 0x8367, operand=0x33)
    pair(copy, 0x8D, 0x8143)
    edge(copy, 0xA2, move, "enter")
    edge(move, 2, 0x8381, operand=0x94)
    edge(move, 0x0F, 0x8381, operand=0x94)
    if single:
        edge(move, 0x1C, 0x8366, operand=0x2F)
        edge(move, 0x24, 0x8366, operand=0x2F)
        edge(move, 0xD6, 0x8379, operand=0x22B)
        edge(move, 0xDB, 0x837B, operand=0x221)
        edge(move, 0xE3, 0x8363, operand=0x38)
        edge(move, 0xEB, 0x8363, operand=0x38)
        edge(move, 0xF0, 0x8379, operand=0x22B)
        edge(move, 0xF5, 0x837B, operand=0x221)
    else:
        edge(move, 0x1C3, 0x8368, operand=0x93)
        edge(move, 0x1D3, 0x8379, operand=0x1B9)
        edge(move, 0x1DA, 0x8379, operand=0x1B9)
        edge(move, 0x1E3, pin, "enter")
        edge(pin, 0x0B, 0x035F)
        edge(move, 0x1E3, pin, "return")
    edge(copy, 0xA2, move, "return")
    edge(0xA481, 0x3D, copy, "return")
    require(all(e.row[1] == CORE and e.row[5] == CORE for e in events), "wrong array image")
    got = [(e.row[2], e.row[3], e.row[4], e.row[6], e.event) for e in events]
    require(len(got) == len(want), "wrong number of array calls")
    for actual, expected in zip(got, want, strict=True):
        require(actual == expected, f"array call {actual} differs from {expected}")


def check_write(frame, caller_hash, code):
    name = TARGETS[code]
    require(frame.row[1] == caller_hash and frame.row[4].startswith("0A") and frame.row[7] == name, "wrong caller")
    if name == ADD:
        check_add(frame, caller_hash, "fast")
        return
    expected = [(TOKENS[name], name, "enter")]
    if code in "XY":
        expected.extend(INVALID)
    elif code in "RUTC":
        expected.append(("06008134", QUERY, "service"))
    expected.append((TOKENS[name], name, "unwind" if code in "XY" else "return"))
    events = list(frame.events())
    if code in "RU":
        check_copy(events[1:-2], code == "U")
        events = events[:1] + events[-2:]
    require(all(e.row[5] == CORE for e in events), "wrong target")
    require([(e.row[6], e.row[7], e.event) for e in events] == expected, "wrong mutation path " + code)
    for event in events:
        if event.row[7] == QUERY:
            require(event.row[4].startswith("2B"), "missing layout MethodSpec")


def replay(hosts, fx, out, caller, group, rows, linked):
    trace, frames = run(hosts, fx, out, caller, group, rows)
    if linked or group == "without-System.Runtime.dll":
        frames = checked_cursors(frames, trace, caller,
                                 {"Set": "EMm", "Single": "Em", "Clear": "Em", "Invalid": "EM"})
    native = Counter(row[3] for row in trace if row[2] == "100B8" and
                     row[3] in {"0000000A", "00000010", "00000012"})
    if not linked:
        require(native == Counter({"0000000A": 10, "00000010": 20, "00000012": 10}), str(native))
        require(all(f.row[7] in {ADD, ITEM} for f in frames), "unexpected old mutation event")
        return
    require(not native, "native mutation replay")
    expected = [(name, code) for name in NAMES for _ in INPUTS for code in PATHS[name]]
    for frame, (entry, code) in zip(frames, expected, strict=True):
        require(frame.row[0] == "Entry::" + entry, "wrong entry")
        check_write(frame, digest(caller), code)
    calls = Counter((r[2], r[3]) for r in trace if r[3] in {TOKENS[SET], TOKENS[REMOVE], TOKENS[CLEAR]})
    require(calls == Counter({("20000", TOKENS[SET]): 5, ("20001", TOKENS[SET]): 5,
                              ("20000", TOKENS[REMOVE]): 15, ("20001", TOKENS[REMOVE]): 5,
                              ("20000", TOKENS[CLEAR]): 10}), "wrong dispatch count")


def check_faults(hosts, fx, out, caller, oracle):
    values, trace, frames = capture(hosts, fx, out, caller, "faults", FAULTS, oracle)
    require(not any(r[2] == "100B8" and r[3] in {"0000000A", "00000010"} for r in trace),
            "native writer used for an exception")
    expected = []
    for name in FAULTS:
        code = "X" if name.startswith("Set") else "Y"
        for x, answer in zip(INPUTS, oracle[name], strict=True):
            if name.endswith("Fault"):
                require(answer == 0 and values[name, x] == (-2147483648, 6), "unexpected fault")
            else:
                require(answer > 0 and values[name, x] == (answer, 0), "exception detail mismatch")
            expected.append(("Entry::" + name, code))
            if name.endswith("Details"):
                expected.append(("Entry::" + name, "length"))
    for (entry, code), frame in zip(expected, frames, strict=True):
        require(frame.row[0] == entry, "wrong fault owner")
        if code == "length":
            require(frame.row[5:8] == (CORE, "060009E2", "System.String::get_Length") and
                    frame.outcome == "return" and not frame.children, "wrong message check")
        else:
            check_write(frame, digest(caller), code)
    log = (out / "faults.priority_plain.log").read_text(encoding="utf-8")
    require(log.count("origin=0x06002452 IL_0008") == 10, "wrong unhandled fault location")


def verify(hosts, runtime, out, baseline, ablated):
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in fx), "unexpected framework")
    caller, oracle = reference(out, "ListWrites", CS, NAMES + FAULTS)
    rows = {name: oracle[name] for name in NAMES}
    if baseline:
        replay(baseline, fx, out, caller, "before", rows, False)
    for missing in ("System.Runtime.dll", "System.Collections.dll", "System.Private.CoreLib.dll"):
        replay(hosts, [p for p in fx if p.name != missing], out, caller, "without-" + missing, rows, False)
    for group, images in (("forward", fx), ("reverse", fx[::-1])):
        replay(hosts, images, out, caller, group, rows, True)
    check_faults(hosts, fx, out, caller, oracle)
    if ablated:
        replay(ablated, fx, out, caller, "ablated", rows, True)
        for suffix in (".dispatch.tsv", ".managed.tsv", ".priority_plain.log", ".bcl_audit_host.log"):
            require((out / ("forward" + suffix)).read_bytes() == (out / ("ablated" + suffix)).read_bytes(),
                    "removing native writes changed " + suffix)
        # Without the old exact registrations there must be no alternate
        # native route. Omit CoreLib and check rejection before executing IL.
        reduced = [path for path in fx if path.name != "System.Private.CoreLib.dll"]
        values, trace, frames = capture(ablated, reduced, out, caller, "absent", NAMES, rows)
        require(not trace and not frames and all(status == 5 for _, status in values.values()),
                "missing writers reached execution")
    print("PASS both hosts, two orders, three omissions, 30 managed mutation returns and 10 unwinds per order")
    print("PASS 10 checked exception messages and 10 unhandled physical ThrowHelper origins")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--ablated", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.baseline, args.ablated)
