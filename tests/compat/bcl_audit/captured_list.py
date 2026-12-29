"""Exercise captured and persistent List<int> fields through the verified LINQ iterator graph."""
from collections import Counter
import json
from pathlib import Path

from external_cases import build
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, run
from sum_int64 import CORE, LINQ, SDK, dependencies, hosts_run, read_rows, verify_host


def source():
    setup = """var items = new System.Collections.Generic.List<int> { 1, 2, 3, 4 };
        int calls = 0;
        """
    bodies = {
        "Early": setup + """var q = items.Where(n => n > 0).Where(n => {
            ++calls; items.Add(n + 8); GC.Collect(); return true;
        }).Select(n => n + 1);
        if (!q.Any(n => n == 2) || calls != 1) return -1;
        if (!q.Any(n => n == 2) || calls != 2) return -2;
        return items.Count * 100 + items[5];""",
        "Next": setup + """var q = items.Select(n => n * 2).Select(n => {
            if (++calls == 1) items.Add(5 + (x & 3));
            GC.Collect(); return n;
        }).Where(n => n > 0);
        try { q.Sum(); return -3; }
        catch (InvalidOperationException) { if (calls != 1) return -4; }
        finally { GC.Collect(); }
        int total = q.Sum();
        return calls * 100 + total;""",
        "Alias": setup + """var target = items;
        var q = items.Where(n => {
            if (++calls == 1) target[2] = 7;
            return n > 1;
        }).Select(n => n + target[0]);
        try { q.Sum(); return -5; }
        catch (InvalidOperationException) { if (calls != 1 || items[2] != 7) return -6; }
        target = new System.Collections.Generic.List<int> { 11 };
        items = null;
        GC.Collect();
        return q.Sum() * 100 + calls;""",
        "Callback": setup + """var q = items.Select(n => {
            if (++calls == 2) { items.Add(5); throw new ArgumentException(); }
            return n;
        }).Where(n => n > 0).Select(n => n + 1);
        try { q.Sum(); return -7; }
        catch (ArgumentException) { if (calls != 2) return -8; }
        GC.Collect();
        return q.Sum() * 100 + calls;""",
        "AllStop": setup + """var q = items.Where(n => n > 0).Select(n => n + 1);
        if (q.All(n => { ++calls; items.Add(7); GC.Collect(); return n > 9; })) return -9;
        if (calls != 1) return -10;
        return q.All(n => { ++calls; return n > 0; }) ? calls * 100 + items.Count : -11;""",
        "AllMove": setup + """var q = items.Select(n => n * 2).Where(n => n > 2).Select(n => n + 1);
        try { q.All(n => { ++calls; items[0] = 5; return true; }); return -12; }
        catch (InvalidOperationException) { if (calls != 1) return -13; }
        GC.Collect();
        return q.All(n => { ++calls; return n > 0; }) ? calls * 100 + items[0] : -14;""",
        "AllArray": """var a = new int[3]; a[0] = 1; a[1] = 2; a[2] = 3;
        int calls = 0;
        bool first = a.All(n => { ++calls; return n < 2; });
        bool second = a.Select(n => n + 1).Where(n => n != 3).All(n => { ++calls; return n < 5; });
        return !first && second ? calls : -15;""",
        "AllEmpty": """var a = new int[0];
        return a.Where(n => n > 1).Select(n => n * 2).All(n => { throw new ArgumentException(); }) ? 1 : -16;""",
        "AllThrow": setup + """var q = items.Where(n => n != 2).Select(n => n + 1);
        try { q.All(n => { if (++calls == 2) throw new ArgumentException(); return true; }); return -17; }
        catch (ArgumentException) { items.Add(5); }
        return q.All(n => { ++calls; return n > 1; }) ? calls : -18;""",
        "AllNull": """var items = new System.Collections.Generic.List<int>();
        try { items.All((Func<int, bool>)null); return -19; }
        catch (ArgumentNullException e) { return e.ParamName == "predicate" ? 1 : -20; }""",
        "AllSource": """try {
            Enumerable.All((System.Collections.Generic.IEnumerable<int>)null, (Func<int, bool>)null);
            return -24;
        } catch (ArgumentNullException e) { return e.ParamName == "source" ? 1 : -25; }""",
        "AllSpan": setup + """bool ok = items.All(n => {
            if (++calls == 1) items[3] = 6;
            GC.Collect();
            return n != 4;
        });
        return ok ? calls * 10 + items[3] : -26;""",
        "CountSpan": setup + """int total = items.Count(n => {
            if (++calls == 1) items.Add(8);
            GC.Collect();
            return n > 1;
        });
        return calls * 100 + total * 10 + items.Count;""",
        "CountMove": setup + """var q = items.Where(n => n > 0).Select(n => n + 3);
        try { q.Count(n => { ++calls; items[3] = n; return n > 1; }); return -27; }
        catch (InvalidOperationException) { if (calls != 1) return -28; }
        GC.Collect();
        int count = q.Count(n => { ++calls; return n > 4; });
        return calls * 10 + count;""",
        "LongMove": setup + """try { items.LongCount(n => { ++calls; items.Add(6); return true; }); return -29; }
        catch (InvalidOperationException) { if (calls != 1) return -30; }
        GC.Collect();
        return (int)items.Select(n => n + 1).Where(n => n > 2).LongCount(n => {
            ++calls; return n < 6;
        }) + calls * 10;""",
        "LongLast": """var items = new System.Collections.Generic.List<int> { 4 };
        int calls = 0;
        try { items.LongCount(n => { ++calls; items[0] = n + 1; return true; }); return -31; }
        catch (InvalidOperationException) { if (calls != 1) return -32; }
        GC.Collect();
        return (int)items.LongCount(n => { ++calls; return n == 5; }) * 10 + calls;""",
        "LongEmptyList": """var items = new System.Collections.Generic.List<int>();
        return (int)items.LongCount(n => { throw new ArgumentException(); });""",
        "LongEmpty": """var a = new int[0];
        return (int)a.LongCount(n => { throw new ArgumentException(); });""",
        "LongChain": setup + """var q = items.Where(n => n >= 2).Where(n => n < 4).Select(n => n + 1);
        long first = q.LongCount(n => { ++calls; return n >= 2; });
        items[0] = 2;
        long second = q.LongCount(n => { ++calls; return n == 3; });
        return (int)(first * 100 + second) + calls * 1000;""",
        "Persistent": "if (saved == null) saved = new Holder { Data = new " +
                      """System.Collections.Generic.List<int> { 2 } };
        GC.Collect();
        var items = saved.Data;
        int calls = 0;
        var q = items.Select(n => n + 1).Where(n => {
            if (++calls == 1) items.Add(4 + (x & 3));
            return true;
        });
        try { q.Sum(); return -21; }
        catch (InvalidOperationException) { if (calls != 1) return -22; }
        GC.Collect();
        return q.Sum() * 100 + saved.Data.Count;""",
        "Drop": """GC.Collect();
        if (saved == null) return -23;
        int value = saved.Data.Count;
        saved.Data = new System.Collections.Generic.List<int> { value + 1 };
        GC.Collect();
        return value;""",
    }
    code, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in bodies.items()})
    return code.replace("    public static int Accelerated", """
    private sealed class Holder { public System.Collections.Generic.List<int> Data; }
    private static Holder saved;

    public static int Accelerated"""), names


def prepare(out):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    return build(out / "caller", "CapturedList", source()[0],
                 "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")


def reference(out, fx, dll):
    result = run(out, "reference", ["dotnet", "exec", "--fx-version", "10.0.14", dll])
    require(result.returncode == 0 and Path(result.stderr.decode().strip()).samefile(fx / "System.Linq.dll"),
            "wrong 10.0.14 reference")
    rows = [row.split("\t") for row in result.stdout.decode().splitlines()]
    require([row[1] for row in rows] == source()[1] and
            all(row[0] == "SumCases" and len(row) == 7 for row in rows), "wrong reference rows")
    return {row[1]: list(map(int, row[2:])) for row in rows if row[1] not in PROBES}


def callback_order():
    # Digits are lambda indices in declaration order. An exclamation mark
    # records a callback unwind. A failed MoveNext never calls another lambda.
    rows = {
        "Early": "01230124", "Next": "012" * 6, "Alias": "00" + "01" * 3,
        "Callback": "0120!" + "012" * 5, "AllStop": "012" + "013" * 5,
        "AllMove": "010123" + "0124" * 4, "AllArray": "0012312123", "AllEmpty": "",
        "AllThrow": "0120012!0130" + "013" * 3, "AllNull": "", "AllSource": "", "AllSpan": "0000",
        "CountSpan": "0000", "CountMove": "012" + "013" * 4, "LongMove": "012" + "123" * 4,
        "LongLast": "01", "LongEmpty": "", "LongEmptyList": "",
        "LongChain": "0" + "0123" * 2 + "01" + "0124" * 3 + "01", "Drop": "",
    }
    orders = {name: row * len(INPUTS) for name, row in rows.items()}
    # Each prior entry left one more element in the shared holder.
    orders["Persistent"] = "".join("01" * (3 + i) for i in range(len(INPUTS)))
    return orders


def validate(raw, events, dll):
    from linked_events import parse_events

    roots = list(parse_events(events))
    require(all(f.row[1] == dll and f.row[5] in (LINQ, CORE) for f in roots), "invalid query or list entry")
    require(not any(r[2] in ("1002F", "10045") for r in raw), "native query or list dispatch")
    require(sum(r[2:4] == ("10079", "00000000") for r in raw) == 140, "missing collection")
    query = [f for f in roots if f.row[5] == LINQ]
    operands = {f.row[4] for f in query}
    calls = [(r[4], r[5], r[1], r[3]) for r in raw if r[2] == "28" and r[3] in operands]
    require(calls == [(f.row[0], *f.row[2:5]) for f in query], "unmatched query entry")
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in raw
             if r[0].startswith("System.Linq.Enumerable::") and r[2] in ("20000", "20001")]
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in query], "unmatched query exit")
    require(Counter(f.row[6] for f in query) ==
            {"060000F1": 80, "06000145": 75, "0600001F": 60, "0600004B": 15, "0600004E": 40,
             "0600010D": 40, "0600001E": 10}, "wrong LINQ overload")
    require(Counter(f.row[6] for f in query if f.outcome == "unwind") ==
            {"0600010D": 20, "0600001F": 20, "0600004B": 5, "0600004E": 10}, "wrong terminal outcome")
    expected = callback_order()
    calls = {name: "" for name in expected}
    entries = Counter()
    moves = Counter()
    failures = Counter()
    terminals = Counter()
    direct = []
    boxed = {
        "0600A470": ("open", "IL_0018", "0A000043"),
        "0600A48F": ("move", "IL_0036", "0A000026"),
        "0600A490": ("current", "IL_0021", "0A000044"),
        "0600A48E": ("dispose", "IL_0043", "0A000027"),
    }
    for key, image, parent, site, operand, target, token, method, event in events:
        name = key.split("::")[-1]
        if event == "enter":
            entries[target, token] += 1
            if token == "0600A48F":
                moves[name] += 1
            if parent == "0600004E" and token in boxed:
                action, offset, member = boxed[token]
                require(image == LINQ and target == CORE and site == offset and operand == member,
                        "wrong boxed list cursor")
                if name == "LongLast":
                    direct.append(action)
            if token == "06002495":
                require(image == target == CORE and parent == "0600A48F" and site == "IL_001A" and operand == token,
                        "wrong enumerator version check")
            if name == "LongLast" and token == "0600A44C":
                direct.append("set")
        elif event == "throw" and token == "06002495":
            require(target == CORE and site == "IL_000A", "wrong version exception")
            failures[name] += 1
            if name == "LongLast":
                direct.append("throw")
        elif event == "callback":
            require(image == LINQ and target == dll and "::<" + name + ">b__" in method, "wrong callback target")
            calls[name] += method.rsplit("_", 1)[1]
            if parent in ("0600001F", "0600004B", "0600004E"):
                require(operand == "0A00004C", "wrong predicate slot")
                terminals[parent, site] += 1
            if name == "LongLast":
                direct.append("predicate")
        elif event == "callback-unwind":
            calls[name] += "!"
    require(calls == expected, "wrong predicate, map or callback failure order")
    require(terminals == {("0600001F", "IL_0034"): 30, ("0600001F", "IL_0063"): 95,
                          ("0600004B", "IL_0038"): 20, ("0600004B", "IL_0069"): 25,
                          ("0600004E", "IL_0029"): 60}, "wrong span or enumerator site")
    failed = ("Next", "Alias", "AllMove", "CountMove", "LongMove", "LongLast", "Persistent")
    require(failures == {name: len(INPUTS) for name in failed}, "missing or premature version check")
    require(moves["Early"] == 10 and not moves["CountSpan"] and not moves["AllSpan"], "wrong source strategy")
    first = ["open", "move", "current", "predicate", "set", "move", "throw", "dispose"]
    retry = ["open", "move", "current", "predicate", "move", "dispose"]
    require(direct == (first + retry) * len(INPUTS), "missing last version check or cleanup")
    require([entries[CORE, k] for k in ("0600A470", "0600A46F", "0600A48D", "0600A48F", "0600A490",
                                       "06002495", "0600A48E")] == [15, 120, 120, 425, 330, 35, 15],
            "wrong List enumeration")
    require([entries[LINQ, k] for k in ("06000062", "06000368", "060003AD", "060001CC")] == [115, 50, 30, 250],
            "wrong span or iterator cleanup")
    return {"linq_entries": len(query), "callbacks": sum(r[-1] == "callback" for r in events),
            "version_failures": sum(failures.values()), "boxed_disposals": entries[CORE, "0600A48E"]}


def compare(out, fx, hosts, dll):
    data = reference(out, fx, dll)
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data)
    counts = validate(*map(read_rows, paths), digest(dll))
    print("PASS captured list query", len(data) * len(INPUTS), json.dumps(counts))


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    output = args.out.resolve()
    compare(output, args.runtime.resolve(), args.hosts.resolve(), prepare(output))
