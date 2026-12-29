"""Replay List<Int32>.Add through both priority hosts. Requires .NET 10.0.14.

Run in a VS x64 shell with --hosts DIR --runtime DIR --out NEW --writes.
Use --item or neither only for historical pairs before writer migration.
Use --writes --legacy-capacity for the pair before the set_Capacity migration.
--baseline DIR additionally asserts the frozen native trace on the same inputs.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from decimal_scale import capture
from external_cases import build
from list_add import COLLECTIONS
import list_gc
from list_value_cursor import checked_cursors
from migration import require


CS = r"""
using System;
using System.Collections.Generic;
public static class Entry {
    public static int New(int x) {
        var list = new List<int>();
        list.Add(x);
        return list[0];
    }
    public static int Spare(int x) {
        var list = new List<int>(4);
        list.Add(x);
        list.Add(~x);
        return list[1];
    }
    public static int Grow(int x) {
        var list = new List<int>(1);
        list.Add(x);
        var e = list.GetEnumerator();
        if (!e.MoveNext()) return -21;
        list.Add(~x);
        if (e.Current != x) return -22;
        try { e.MoveNext(); return -23; } catch (InvalidOperationException) {}
        return list[0] == x && list[1] == ~x ? 73 : -24;
    }
    public static int Missing(int x) {
        List<int> list = null;
        try { list.Add(x); return -1; } catch (NullReferenceException) { return 79; }
    }
    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] { New, Spare, Grow, Missing })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
"""
QUOTA = r"""
using System;
using System.Collections.Generic;
public static class Entry {
    public static int Exhaust(int x) {
        var target = new List<int>(1);
        var occupied = new List<int>((1 << 20) - 1);
        target.Add(x);
        target.Add(~x);
        return occupied.Count + target[1];
    }
    public static int EmptyShort(int x) {
        var target = new List<int>();
        _ = new List<int>((1 << 20) - 3);
        target.Add(x);
        return target[0];
    }
    public static int EmptyExact(int x) {
        var target = new List<int>();
        _ = new List<int>((1 << 20) - 4);
        target.Add(x);
        return target[0];
    }
    public static int Exact(int x) {
        var target = new List<int>(1);
        _ = new List<int>((1 << 20) - 2);
        target.Add(x);
        target.Add(~x);
        return target[0];
    }
    public static int Release(int x) {
        var target = new List<int>(1);
        var occupied = new List<int>((1 << 20) - 1);
        occupied.Capacity = (1 << 20) - 2;
        target.Add(x);
        target.Add(~x);
        return target[0];
    }
    public static int Charged(int x) {
        var target = new List<int>(1);
        _ = new List<int>((1 << 20) - 5);
        target.Add(x);
        target.Add(~x);
        var next = new List<int>();
        next.Add(x);
        return next[0];
    }
    public static int Recovered(int x) {
        var target = new List<int>(1);
        target.Add(x);
        target.Add(~x);
        return target[0];
    }
    public static void Main() {
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] {
            Exhaust, EmptyShort, EmptyExact, Exact, Release, Charged, Recovered })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
"""
NAMES = ("New", "Spare", "Grow", "Missing")
LIST = "System.Collections.Generic.List`1::"
ADD = LIST + "Add"


def reference(out, label, source, names):
    project = "<OutputType>Exe</OutputType><OutputPath>bin/Release/</OutputPath>" + PROJECT
    path = build(out / ("caller_" + label), label, source, project)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", path],
                            capture_output=True, check=True, timeout=90)
    require(digest(Path(oracle.stderr.decode().strip())) == CORE, "oracle CoreLib mismatch")
    (out / (label + ".oracle.tsv")).write_bytes(oracle.stdout)
    rows = {}
    for line in oracle.stdout.decode().splitlines():
        owner, name, *outputs = line.split("\t")
        require(owner == "Entry" and name not in rows and len(outputs) == len(INPUTS), line)
        rows[name] = list(map(int, outputs))
    require(tuple(rows) == names, "oracle entries")
    return path, rows


def run(hosts, fx, out, caller, group, oracle):
    values, trace, frames = capture(hosts, fx, out, caller, group, tuple(oracle), oracle)
    for name, expected in oracle.items():
        for x, want in zip(INPUTS, expected, strict=True):
            require(values[name, x] == (want, 0), f"{group} {name} {x} {values[name, x]}")
    return trace, frames


def check_copy3(events, at):
    """Consume one complete set_Capacity -> Array.Copy(Array,Array,int) subtree."""
    matches = [(index, event) for index, event in enumerate(events) if event.row[6] == "0600027E"]
    require(len(matches) == 2 and matches[0][0] == at, "wrong three-argument copy count or position")
    last, end = matches[-1]
    start = matches[0][1]
    require(start.row == end.row and start.event == "enter" and end.event == "return" and
            start.row[1:] == (CORE, "0600A444", "IL_003D", "0600027E", CORE, "0600027E", "System.Array::Copy"),
            "expected managed three-argument Array.Copy")
    nested = events[at + 1:last]
    require(all(e.row[1] == CORE and e.row[5] == CORE and e.event in {"enter", "return", "service"}
                for e in nested), "wrong copy dependency image or event")
    calls = [(e.row[3], e.row[6], e.event) for e in nested if e.row[2] == "0600027E"]
    expected = [("IL_0007", "0600811B", "service"), ("IL_000F", "0600811B", "service")]
    for site, method in (("0014", "06008147"), ("001C", "06008149"), ("0026", "06000269"),
                         ("0030", "06000269")):
        expected.extend(("IL_" + site, method, outcome) for outcome in ("enter", "return"))
    expected.extend([("IL_0043", "06008361", "service"), ("IL_004F", "06008361", "service"),
                     ("IL_005B", "06008143", "enter"), ("IL_005B", "06008143", "return"),
                     ("IL_006E", "06001EAB", "enter"), ("IL_006E", "06001EAB", "return")])
    require(calls == expected and nested[-1].row[7] == "System.SpanHelpers::Memmove",
            "wrong Array.Copy path")
    require(any(e.row[2] == "06001EAB" and e.row[6] == "06008381" and e.event == "service"
                for e in nested), "missing checked byte-offset service")
    return events[:at] + events[last + 1:]


def check_add(frame, caller_hash, route, historical=False):
    require(frame.row[1] == caller_hash and frame.row[4].startswith("0A"), "unexpected Add source")
    expected = [("0600A450", ADD, "enter")]
    if route != "fast":
        expected += [("0600A451", LIST + "AddWithResize", "enter"),
                     ("0600A461", LIST + "Grow", "enter"),
                     ("0600A463", LIST + "GetNewCapacity", "enter"),
                     ("0600A463", LIST + "GetNewCapacity", "return"),
                     ("0600A444", LIST + "set_Capacity", "enter")]
        if route == "copy" and historical:
            expected.append(("0600027E", "System.Array::Copy", "service"))
        expected += [("0600A444", LIST + "set_Capacity", "return"),
                     ("0600A461", LIST + "Grow", "return"),
                     ("0600A451", LIST + "AddWithResize", "return")]
    expected.append(("0600A450", ADD, "return"))
    events = list(frame.events())
    if route == "copy" and not historical:
        events = check_copy3(events, 6)
    require(all(e.row[5] == CORE for e in events), "wrong linked module")
    require([(e.row[6], e.row[7], e.event) for e in events] == expected, "unexpected Add path")


def native(trace, frames):
    require(not frames, "unexpected managed fallback")
    counts = Counter(row[0] for row in trace if row[2:4] == ["100B8", "0000000B"])
    require(counts == Counter({"Entry::New": 5, "Entry::Spare": 10, "Entry::Grow": 10}), str(counts))


def checked_add_frames(frames, trace, caller, names, item):
    if not item:
        return frames
    require(not any(row[2:4] == ["100B8", "00000009"] for row in trace), "native item")
    reads = [f for f in frames if f.row[7] == LIST + "get_Item"]
    require([f.row[0] for f in reads] == ["Entry::" + name for name in names], "item call order")
    require(all(not f.children and f.outcome == "return" and f.row[1] == digest(caller) and
                f.row[4].startswith("0A") and f.row[5:7] == (CORE, "0600A44B") for f in reads),
            "unexpected item path")
    return [f for f in frames if f.row[7] != LIST + "get_Item"]


def verify_limits(hosts, fx, out, item, legacy_capacity):
    # The CLR does not impose the invocation-local item limit. Preserve its
    # successful answers and check the distinct NovaCLR failure contract.
    routes = {"Exhaust": ("fast",), "EmptyShort": (), "EmptyExact": ("empty",),
              "Exact": ("fast", "copy"), "Release": ("fast", "copy"),
              "Charged": ("fast", "copy"), "Recovered": ("fast", "copy")}
    failures = {"Exhaust", "EmptyShort", "Charged"}
    caller, rows = reference(out, "ListQuota", QUOTA, tuple(routes))
    values, trace, frames = capture(hosts, fx, out, caller, "quota", tuple(rows), rows)
    log = (out / "quota.priority_plain.log").read_text(encoding="utf-8")
    for name in failures:
        require(log.count(f"list storage limit [ListQuota.dll!Entry.{name}] origin=0x0600A444 IL_0021 "
                          "[System.Private.CoreLib.dll!System.Collections.Generic.List`1.set_Capacity]")
                == len(INPUTS), "missing physical allocation failure " + name)
    for name, answers in rows.items():
        for x, reference_value in zip(INPUTS, answers, strict=True):
            sentinel = 2147483647 if reference_value == -2147483648 else -2147483648
            want = (sentinel, 7) if name in failures else (reference_value, 0)
            require(values[name, x] == want, f"quota {name} {x} {values[name, x]} vs {want}")
    require(not any(r[2:4] == ["100B8", "0000000B"] for r in trace), "retried Add natively")
    if not legacy_capacity:
        from list_capacity_calls import capacity
        setters = [f for f in frames if f.row[7] == LIST + "set_Capacity"]
        require(len(setters) == len(INPUTS), "missing Release assignment")
        for setter in setters:
            capacity(setter, digest(caller), "Release", "s")
        frames = [f for f in frames if f.row[7] != LIST + "set_Capacity"]
    names = [name for name in routes if name not in failures for _ in INPUTS]
    frames = checked_add_frames(frames, trace, caller, names, item)
    expected = [(name, route) for name in routes for _ in INPUTS for route in routes[name]]
    for frame, (name, route) in zip(frames, expected, strict=True):
        require(frame.row[0] == "Entry::" + name, "published a failed Add as successful")
        check_add(frame, digest(caller), route, legacy_capacity)
    print("PASS expected VM quota failures=15, exact boundary/release/recovery=20")


def verify(hosts, runtime, out, baseline, ablated, item=False, writes=False, legacy_capacity=False):
    legacy_capacity = legacy_capacity or not writes
    item = item or writes
    out.mkdir(parents=True)
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in fx), "unexpected framework")
    caller, rows = reference(out, "AddCalls", CS, NAMES)
    require(rows["Grow"] == [73] * 5 and rows["Missing"] == [79] * 5, "enumerator or null oracle")
    if baseline:
        native(*run(baseline, fx, out, caller, "baseline", rows))
    for missing in ("System.Collections.dll", "System.Private.CoreLib.dll"):
        reduced = [p for p in fx if p.name != missing]
        native(*run(hosts, reduced, out, caller, "without-" + missing, rows))
    expected = [(name, route) for name, routes in (("New", ("empty",)), ("Spare", ("fast", "fast")),
                                                   ("Grow", ("fast", "copy")))
                for _ in INPUTS for route in routes]
    for group, loads in (("forward", fx), ("reverse", fx[::-1])):
        trace, frames = run(hosts, loads, out, caller, group, rows)
        require(not any(r[2:4] == ["100B8", "0000000B"] for r in trace), "native Add fallback")
        if not legacy_capacity:
            frames = checked_cursors(frames, trace, caller, {"Grow": "EMCm"})
        names = ["New"] * 5 + ["Spare"] * 5 + ["Grow"] * 10
        frames = checked_add_frames(frames, trace, caller, names, item)
        require(len(frames) == len(expected), "Add root count")
        for frame, (name, route) in zip(frames, expected, strict=True):
            require(frame.row[0] == "Entry::" + name, "wrong caller")
            check_add(frame, digest(caller), route, legacy_capacity)
    if ablated:
        run(ablated, fx, out, caller, "ablated", rows)
        for suffix in (".dispatch.tsv", ".managed.tsv", ".priority_plain.log", ".bcl_audit_host.log"):
            require((out / ("forward" + suffix)).read_bytes() == (out / ("ablated" + suffix)).read_bytes(),
                    "removing native Add changed " + suffix)
    caller, rows = reference(out, "ListGc", list_gc.CS, list_gc.NAMES)
    require(list(rows.values()) == [[701 + i] * 5 for i in range(5)], "GC oracle")
    trace, frames = run(hosts, fx, out, caller, "gc", rows)
    require(not any(r[2:4] == ["100B8", "0000000B"] for r in trace), "native GC Add fallback")
    codes = {2: "N", 6: "S", 16: "R", 18: "L", 29: "E", 30: "C", 31: "M"}
    services = {("100B8", f"{op:08X}"): label for op, label in codes.items()}
    services.update({("1007D", "00000000"): "n", ("10079", "00000000"): "G",
                     ("20000", "0600A450"): "A"})
    if not legacy_capacity:
        from list_capacity_calls import capacity
        paths = {name: "".join(s for s in seq if s in "EMC") for name, seq in list_gc.SEQUENCES.items()}
        paths.update(Invalidated="EMCCCmmEMCM", SeparateOwners="EEMMCCmEMCMCMMCM")
        frames = checked_cursors(frames, trace, caller, paths)
        services.update({("20000", "0600A46F"): "E", ("20000", "0600A490"): "C",
                         ("20000", "0600A48F"): "M", ("20001", "0600A48F"): "M"})
        require(not any(r[2:4] == ["100B8", "00000006"] for r in trace), "native capacity replay")
        services[("20000", "0600A444")] = "S"
        setters = [f for f in frames if f.row[7] == LIST + "set_Capacity"]
        require(len(setters) == len(INPUTS), "missing GC capacity root")
        for setter in setters:
            capacity(setter, digest(caller), "Reallocated", "b")
        frames = [f for f in frames if f.row[7] != LIST + "set_Capacity"]
    if writes:
        from list_write_linked import CLEAR, REMOVE, check_write
        require(not any(r[2] == "100B8" and r[3] in ("00000010", "00000012") for r in trace),
                "native list write replay")
        services[("20000", "0600A481")] = "R"
        services[("20000", "0600A458")] = "L"
        writers = [f for f in frames if f.row[7] in {CLEAR, REMOVE}]
        paths = {"DroppedOwner": "T", "Reallocated": "R", "Invalidated": "C",
                 "EmptyPrefix": "C", "SeparateOwners": "T"}
        require(Counter(f.row[0] for f in writers) ==
                Counter({"Entry::" + name: 5 for name in paths}), "wrong GC mutation roots")
        for writer in writers:
            check_write(writer, digest(caller), paths[writer.row[0].removeprefix("Entry::")])
        frames = [f for f in frames if f.row[7] not in {CLEAR, REMOVE}]
    sequences = {"Entry::" + name: "" for name in list_gc.NAMES}
    for index, row in enumerate(trace):
        label = services.get(tuple(row[2:4]))
        if label:
            previous = trace[index - 1]
            opcode = "73" if label == "N" else "6F" if label in "SARLE" else "28"
            require(index and previous[1] == row[1] and previous[4:] == row[4:] and
                    previous[2] == opcode and previous[3].startswith("0A"), "missing GC call site")
            sequences[row[4]] += label
    for name, sequence in list_gc.SEQUENCES.items():
        require(sequences["Entry::" + name] == sequence * len(INPUTS), "GC order " + name)
    roots = [frame for frame in frames if frame.row[7] == ADD]
    for frame in roots:
        check_add(frame, digest(caller), "fast")
    want = {"Entry::" + name: 5 * seq.count("A") for name, seq in list_gc.SEQUENCES.items()}
    require(Counter(f.row[0] for f in roots) == want, "wrong Add GC roots")
    readers = [f for f in frames if f.row[7] != ADD]
    require(len(readers) == 20 and all(f.outcome == "return" and not f.children and f.row[5] == CORE
            and f.row[7] in {LIST + "get_Capacity", LIST + "get_Count"} for f in readers), "reader trace")
    require(sum(r[2:4] == ["10079", "00000000"] for r in trace) == 30, "collection count")
    verify_limits(hosts, fx, out, item, legacy_capacity)
    print(f"PASS both hosts, 2 load orders, 2 dependency omissions, GC Add roots={len(roots)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--ablated", type=Path, help="host pair built with the old native Add row removed")
    parser.add_argument("--item", action="store_true", help="also require managed get_Item on complete loads")
    parser.add_argument("--writes", action="store_true", help="also require managed item, RemoveAt and Clear")
    parser.add_argument("--legacy-capacity", action="store_true", help="expect historical native Copy and setter")
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.baseline,
           args.ablated, args.item, args.writes, args.legacy_capacity)
