"""Public Int32 Sum over standard containers and deferred sequences.

Run python -B tests/compat/bcl_audit/sum_sources.py --hosts BIN --runtime FX --out NEW
from the source root with SDK 10.0.403, Windows x64 .NET 10.0.14 and both
priority hosts. Exit zero requires agreement with Microsoft and original Sum IL.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path.cwd() / "tests/compat/bcl_audit"))
from decimal_scale import INPUTS, capture, digest, table
from external_cases import build
from migration import require
from sum_il import IMAGES, PATCH, SDK
from sum_trace import checked_images
from sum_reentry import SLOTS


LINQ = IMAGES["System.Linq.dll"]
CORE = IMAGES["System.Private.CoreLib.dll"]
SUM = "System.Linq.Enumerable::Sum"


TEMPLATE = r"""
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Globalization;
using System.Linq;
using System.Reflection;
public static class Entry
{
    static int caught;
    static int CheckedNext(int x) => checked(x + 1);

    static int Fold(IEnumerable<int> items)
    {
        GC.Collect();
        return Enumerable.Sum(items);
    }

    static IEnumerable<int> Keep(IEnumerable<int> items) => items;
    static IEnumerable<T> Relay<T>(IEnumerable<T> items) => items;

    /* METHODS */

    static void Probe(string name, Func<int,int> method)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (int input in inputs)
        {
            caught = 0;
            int value = method(input);
            Console.WriteLine($"{name}\t{input}\t{value}\t{caught}");
        }
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.Error.WriteLine(Environment.Version);
        Console.Error.WriteLine(typeof(Enumerable).Assembly.Location);
        Console.Error.WriteLine(typeof(int).Assembly.Location);
        foreach (Type type in typeof(Entry).Assembly.GetTypes())
        foreach (var m in type.GetMethods(BindingFlags.Instance | BindingFlags.Static | BindingFlags.Public
                                           | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
            Console.Error.WriteLine($"{m.MetadataToken:X8}\t{type.FullName}::{m.Name}");
        /* CALLS */
    }
}
"""


def source():
    methods = {}

    def add(name, setup, expression):
        methods[name] = f"""public static int {name}(int x)
    {{
        {setup}
        try {{ return {expression}; }}
        catch (OverflowException ex) {{ caught = 1; return ex.HResult; }}
        catch (ArgumentNullException ex) {{ caught = 2; return ex.HResult; }}
    }}"""

    for kind, op in (("Queue", "Enqueue"), ("Stack", "Push"), ("HashSet", "Add"),
                     ("SortedSet", "Add"), ("Collection", "Add")):
        init = f"var q = new {kind}<int>();"
        data = init + f" q.{op}(x); q.{op}(1); q.{op}(-1);"
        add(kind + "Empty", init, "Enumerable.Sum(q)")
        add(kind + "Direct", data, "Enumerable.Sum(q)")
        add(kind + "Fold", data, "Fold(q)")
        add(kind + "Keep", data, "Enumerable.Sum(Keep(q))")
        add(kind + "Relay", data, "Fold(Relay(q))")
        add(kind + "Alias", data + f" IEnumerable<int> s = Relay(q); q.{op}(9); GC.Collect();",
            "Enumerable.Sum(s)")
        add(kind + "Branch", data + " IEnumerable<int> s = x < 0 ? q : new int[] { x, 1 }; GC.Collect();",
            "Enumerable.Sum(s)")
        add(kind + "Select", data, "q.Where(n => n != 1).Select(n => n).Sum()")
    add("QueueWrap", "var q = new Queue<int>(3); q.Enqueue(9); q.Enqueue(x); q.Enqueue(-1);"
        " q.Dequeue(); q.Enqueue(1);", "q.Sum()")
    add("Mixed", "var a = new Queue<int>(); a.Enqueue(x); a.Enqueue(1);"
        " var b = new Stack<int>(); b.Push(x); b.Push(-1);"
        " IEnumerable<int> source = x < 0 ? b : a;", "Fold(source)")
    add("Range", "", "Enumerable.Range(-4, 9).Sum()")
    add("Repeat", "", "Enumerable.Repeat(x, 2).Sum()")
    add("Empty", "", "Enumerable.Empty<int>().Sum()")
    add("Null", "", "Enumerable.Sum((IEnumerable<int>)null)")
    add("ArrayFold", "", "Fold(new int[] { x, 1 })")
    add("ListFold", "var q = new List<int>(); q.Add(x); q.Add(-1);", "Fold(q)")
    add("Conditional", "IEnumerable<int> s = x < 0 ? Enumerable.Repeat(x, 2) : new int[] { x, 1 };",
        "s.Sum()")
    add("RangeWhere", "", "Enumerable.Range(-7, 12).Where(v => v < 1).Select(v => v * 2).Sum()")
    add("RangeSelect", "", "Enumerable.Range(0, 3).Select(v => v == 0 ? x : v).Sum()")
    add("RangeEmpty", "", "Enumerable.Range(1, 4).Where(n => n < 0).Sum()")
    add("SelectOverflow", "", "Enumerable.Repeat(x, 1).Select(CheckedNext).Sum()")
    add("ReadOnly", "var q = new List<int>(); q.Add(x); q.Add(1);", "Fold(q.AsReadOnly())")
    calls = "\n        ".join(f"Probe(nameof({name}), {name});" for name in methods)
    text = TEMPLATE.replace("/* METHODS */", "\n\n    ".join(methods.values()))
    return text.replace("/* CALLS */", calls), list(methods)


def verify_events(dll, methods, trace, frames, caught):
    roots = [f for f in frames if f.row[5:7] == (LINQ, "0600010D")]
    # A closure can read captured fields between the call and the final
    # dispatch event. Pair the exact MemberRef, not the preceding trace row.
    member, = {f.row[4] for f in roots}
    calls = []
    pending = None
    for row in trace:
        if row[2:4] == ["28", member]:
            require(pending is None, "overlapping direct Sum calls")
            pending = row
        if row[0] == SUM and row[3] == "0600010D":
            require(pending is not None, "missing direct Sum call")
            calls.append((pending, row))
            pending = None
    require(pending is None and len(calls) == len(roots) == len(caught), "incomplete Sum trace")
    require(not any(r[2:4] == ["1002F", "00000006"] for r in trace), "native Sum fallback")
    counts = Counter()
    evidence = []
    for ((name, x), error), (site, dispatch), root in zip(caught.items(), calls, roots, strict=True):
        entry = "Entry::" + name
        reason = f"{name}({x})"
        require(site[2] == "28" and site[3].startswith("0A") and site[4] == entry and
                methods[site[5]] == site[0], "call site " + reason)
        require(dispatch == [SUM, site[1], "20001" if error else "20000", "0600010D", *site[4:]],
                "Sum dispatch " + reason)
        require(root.row == (entry, dll, site[5], site[1], site[3], LINQ, "0600010D", SUM)
                and root.outcome == ("unwind" if error else "return"), "Sum root " + reason)
        span = name in ("Empty", "ListFold", "ArrayFold") or (
            (name.endswith("Branch") or name == "Conditional") and x >= 0)
        branch = "null" if name == "Null" else "span" if span else "enumerate"
        counts[branch] += 1
        events = list(root.events())
        bodies = [e.row[6] for e in events if e.event == "enter" and e.row[5] == LINQ]
        expected = ["0600010D", "06000112"]
        expected.extend(["06000555", "0600055E"] if branch == "null" else ["06000062"])
        if span:
            expected.append("06000113")
        require(bodies == expected, "wrong LINQ path " + reason + str(bodies))
        throws = [e.row[1:4] for e in events if e.event == "throw"]
        callback_fault = name == "SelectOverflow" and error == 1
        want = []
        if error == 2:
            want = [(LINQ, "06000555", "IL_000B")]
        elif error and not callback_fault:
            want = [(CORE, "0600167F", "IL_0002")]
        require(throws == want, "wrong exception origin " + reason)
        order = ""
        selector = name.endswith("Select") or name in ("RangeWhere", "SelectOverflow")
        for event in events:
            row = event.row
            if event.event == "service" and row[1:3] == (LINQ, "06000112"):
                slot = next((k for k, v in SLOTS.items() if row[3:7] == (*v[:2], CORE, v[2])), None)
                require(slot, "unrecognized iterator service " + reason)
                order += slot
            if event.event.startswith("callback"):
                require(selector and row[1:5] == (LINQ, "06000112", "IL_0051", "0A000026") and
                        row[5] == dll and methods[row[6]] == row[7], "wrong delegate target " + reason)
                require(row[7] == "Entry::CheckedNext" if name == "SelectOverflow" else
                        f"::<{name}>" in row[7], "unrelated selector " + reason)
                order += {"callback": "C", "callback-return": "S", "callback-unwind": "X"}[event.event]
        if branch == "enumerate":
            repeated = "MCSR" if selector else "MR"
            tail = "MCXD" if callback_fault else "D" if error else "MD"
            require(order == "O" + repeated * order.count("R") + tail, "enumeration " + reason + order)
        else:
            require(not order, "unexpected enumeration " + reason)
        origin = "selector" if callback_fault else "addition" if error == 1 else "null" if error else "ok"
        counts[origin + "_outcome"] += 1
        evidence.append((name, x, site[5], site[1], site[3], branch, order, origin))
    return counts, evidence


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    opts = parser.parse_args()
    out, runtime, hosts = (p.resolve() for p in (opts.out, opts.runtime, opts.hosts))
    out.mkdir(parents=True)
    images = checked_images(runtime)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, names = source()
    dll = build(out / "caller", "SumSources", code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    files = [*images, dll, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {p.name: digest(p) for p in files}
    proc = subprocess.run(["dotnet", "exec", "--fx-version", PATCH, dll], cwd=out, timeout=120,
                          capture_output=True, check=True)
    (out / "reference.tsv").write_bytes(proc.stdout)
    (out / "reference.err").write_bytes(proc.stderr)
    version, linq, core, *tokens = proc.stderr.decode("utf-8").splitlines()
    methods = dict(line.split("\t") for line in tokens)
    require(version == PATCH and Path(linq).samefile(runtime / "System.Linq.dll") and
            Path(core).samefile(runtime / "System.Private.CoreLib.dll"), "runtime mismatch")
    oracle = {n: [] for n in names}
    caught = {}
    cases = ((n, x) for n in names for x in INPUTS)
    for (name, x), line in zip(cases, proc.stdout.decode("ascii").splitlines(), strict=True):
        method, raw, value, error = line.split("\t")
        require((method, int(raw)) == (name, x), line)
        require(error == "0" or (error, value) in (("1", "-2146233066"), ("2", "-2147467261")), line)
        oracle[name].append(int(value))
        caught[name, x] = int(error)
    results, trace, frames = capture(hosts, images, out, dll, "loaded", names, oracle)
    errors = Counter(k for (k, x), (value, status) in results.items()
                     if status or value != oracle[k][INPUTS.index(x)])
    require(not errors, f"host mismatches {dict(errors)}")
    counts, evidence = verify_events(digest(dll), methods, trace, frames, caught)
    table(out / "evidence.tsv", "method input token site operand branch order origin", evidence)
    require(hashes == {p.name: digest(p) for p in files}, "input drift")
    summary = dict(cases=len(evidence), counts=counts, sha256=hashes)
    (out / "summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print("PASS", len(evidence), dict(counts))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
