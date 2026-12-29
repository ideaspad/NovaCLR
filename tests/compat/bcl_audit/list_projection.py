"""Check List<Int32> sources against the 10.0.14 iterator and enumerator bodies."""
from collections import Counter
import json
from pathlib import Path

from external_cases import build
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, run
from sum_int64 import CORE, LINQ, SDK, dependencies, hosts_run, read_rows, verify_host


def source():
    setup = """var items = new System.Collections.Generic.List<int>();
        items.Add(1); items.Add(2); items.Add(3);
        int calls = 0;
        """
    methods = {
        "WhereSum": setup + """var q = items.Where(v => { ++calls; GC.Collect(); return v > 1; });
        if (calls != 0) return -100;
        items.Add(4);
        int a = q.Sum();
        items.Add(5 + (x & 3));
        return (calls << 16) ^ (a << 8) ^ q.Sum();""",
        "WhereAny": setup + """var q = items.Where(v =>
        {
            if (++calls > 2) throw new InvalidOperationException();
            return v > 1;
        });
        int seen = 0;
        bool yes = q.Any(v => { ++seen; return v == 2; });
        return yes ? calls * 10 + seen : -101;""",
        "Empty": """var items = new System.Collections.Generic.List<int>();
        var q = items.Where(v => { throw new InvalidOperationException(); });
        return q.Sum();""",
        "Retry": setup + """var q = items.Where(v =>
        {
            if (++calls == 2) throw new ArgumentException();
            return v != 2;
        });
        try { q.Sum(); return -102; }
        catch (ArgumentException) { items.Add(x & 7); }
        int value = q.Sum();
        return value + calls * 100;""",
        "SelectSum": setup + """var q = items.Select(v => { ++calls; return v + (x & 3); });
        items.Add(5);
        int a = q.Sum();
        return a * 100 + q.Sum() + calls * 10000;""",
        "SelectAny": setup + """var q = items.Select(v =>
        {
            if (++calls == 3) throw new InvalidOperationException();
            return v * 2;
        });
        return q.Any(v => v > 3) ? calls : -103;""",
        "Fused": setup + """int maps = 0;
        var q = items.Where(v => { ++calls; return v != 2; })
                     .Select(v => { ++maps; return v * 10 + (x & 7); });
        items.Add(4);
        int value = q.Sum();
        return value + calls * 10000 + maps * 1000;""",
        "Reverse": setup + """int tests = 0;
        var q = items.Select(v => { ++calls; return v * 2; })
                     .Where(v => { ++tests; return v > 2; });
        return q.Sum() + calls * 100 + tests * 10;""",
        "NullPredicate": setup + """try { items.Where((Func<int, bool>)null); return -104 - calls; }
        catch (ArgumentNullException e) { return e.ParamName == "predicate" ? 1 : 0; }""",
    }
    return caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})


def prepare(out):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    return build(out / "caller", "ListQuery", source()[0],
                 "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")


def reference(out, fx, dll):
    result = run(out, "reference", ["dotnet", "exec", "--fx-version", "10.0.14", dll])
    require(result.returncode == 0 and Path(result.stderr.decode().strip()).samefile(fx / "System.Linq.dll"),
            "wrong 10.0.14 reference")
    rows = [row.split("\t") for row in result.stdout.decode().splitlines()]
    require([row[1] for row in rows] == source()[1] and
            all(row[0] == "SumCases" and len(row) == 7 for row in rows), "wrong reference rows")
    return {row[1]: list(map(int, row[2:])) for row in rows if row[1] not in PROBES}


def validate(raw, events, dll):
    from linked_events import LinkedFrame, parse_events

    roots = list(parse_events(events))
    require(all(isinstance(f, LinkedFrame) and f.row[1] == dll for f in roots), "wrong call root")
    require(not any(r[2] == "1002F" for r in raw), "native LINQ dispatch")
    query = [f for f in roots if f.row[5] == LINQ]
    operands = {f.row[4] for f in query}
    calls = [(r[4], r[5], r[1], r[3]) for r in raw if r[2] == "28" and r[3] in operands]
    require(calls == [(f.row[0], *f.row[2:5]) for f in query], "unmatched LINQ caller")
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in raw
             if r[0].startswith("System.Linq.Enumerable::") and r[2] in ("20000", "20001")]
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in query], "unmatched query exit")
    require(Counter(f.row[6] for f in query) == {"06000145": 35, "060000F1": 20, "0600010D": 45, "0600001E": 10},
            "wrong LINQ roots")
    require(all(f.row[5] == LINQ or f.row[5:7] == (CORE, "0600A450") for f in roots), "unexpected root")
    require(len(roots) - len(query) == 145, "missing List.Add")

    # Compare the ordered list-value operations for each reference input.
    # Each element is advanced, read and then passed to the predicate or map.
    start = ["open", "ctor"]
    step = ["move", "current"]
    where = step + ["predicate"]
    select = step + ["project"]
    end = ["move", "dispose", "dispose"]
    expected = {
        "WhereSum": start + where * 4 + end + ["clone"] + start + where * 5 + end,
        "WhereAny": start + where * 2 + ["match", "dispose"],
        "Empty": start + end,
        "Retry": start + where * 2 + ["fault", "dispose", "clone"] + start + where * 4 + end,
        "SelectSum": start + select * 4 + end + ["clone"] + start + select * 4 + end,
        "SelectAny": start + (select + ["match"]) * 2 + ["dispose"],
        "Fused": ["fuse"] + start + where + ["project"] + where + (where + ["project"]) * 2 + end,
        "Reverse": ["wrap"] + start + (select + ["predicate"]) * 3 +
                   ["move", "dispose", "close", "dispose", "dispose", "close", "dispose"],
        "NullPredicate": [],
    }
    actual = {name: [] for name in expected}
    counts = Counter()
    sites = {
        "06000384": ("0054", "0031"),  # ListWhereIterator
        "060002C9": ("002F", "0043"),  # ListSelectIterator
        "060003A2": ("005F", "0031"),  # ListWhereSelectIterator
    }
    actions = {"060001CC": "dispose", "06000368": "close", "06000383": "clone",
               "060002C8": "clone", "06000385": "fuse", "060001D0": "wrap"}
    listeners = {("06000384", "IL_003E"): ("predicate", "0A00027F"),
                 ("060002C9", "IL_0048"): ("project", "0A000298"),
                 ("060003A2", "IL_003E"): ("predicate", "0A00027F"),
                 ("060003A2", "IL_004D"): ("project", "0A000298"),
                 ("06000369", "IL_003E"): ("predicate", "0A00027F"),
                 ("0600001E", "IL_0063"): ("match", "0A00004C")}
    for key, src, parent, site, operand, target, token, method, event in events:
        name = key.split("::")[-1]
        action = None
        if event == "enter" and token in ("0600A46F", "0600A48F", "0600A490"):
            require(parent in sites and src == LINQ and target == CORE, "wrong list transition")
            move, current = sites[parent]
            action, offset, member = {"0600A46F": ("open", "0018", "0A000328"),
                                      "0600A48F": ("move", move, "0A00032A"),
                                      "0600A490": ("current", current, "0A00032B")}[token]
            require(site == "IL_" + offset and operand == member, "wrong list call site")
        elif event == "enter" and token == "0600A48D":
            require(src == target == CORE and (parent, site, operand) == ("0600A46F", "IL_0001", "0A00205C"),
                    "wrong enumerator constructor")
            action = "ctor"
        elif event == "enter" and target == LINQ:
            action = actions.get(token)
            counts[token] += 1
        elif event == "callback":
            require((parent, site) in listeners and src == LINQ and target == dll, "wrong callback origin")
            action, member = listeners[(parent, site)]
            index = int(action == "match" or (action, name) in (("project", "Fused"), ("predicate", "Reverse")))
            require(operand == member and "::<" + name + ">b__" in method and method.endswith("_" + str(index)),
                    "wrong callback target")
        elif event == "callback-unwind":
            require(name == "Retry" and parent == "06000384", "wrong listener failure")
            action = "fault"
        if action:
            actual[name].append(action)
            counts[action] += 1
    for name, order in expected.items():
        require(actual[name] == order * len(INPUTS), "list enumeration mismatch " + name)
    require((counts["06000384"], counts["060002C9"], counts["060003A2"], counts["06000369"]) ==
            (85, 80, 20, 15), "wrong concrete iterator")
    require(counts["060003A0"] == counts["06000366"] == 5, "wrong composed constructor")
    return {name: count for name, count in counts.items() if not name.startswith("06")}


def compare(out, fx, hosts, dll):
    data = reference(out, fx, dll)
    images = dependencies(fx)
    result, paths = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    counts = validate(*map(read_rows, paths), digest(dll))
    files = [dll, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    summary = {"rows": len(data) * len(INPUTS), "events": counts, "sha256": {str(f): digest(f) for f in files}}
    (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print("PASS list projections", summary["rows"], json.dumps(counts))


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    output = args.out.resolve()
    compare(output, args.runtime.resolve(), args.hosts.resolve(), prepare(output))
