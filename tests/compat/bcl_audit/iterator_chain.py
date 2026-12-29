"""Compare closed Int32 Windows LINQ iterator chains, closure calls and cleanup."""
from collections import Counter
import json
from pathlib import Path

from external_cases import build
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, run
from sum_int64 import CORE, LINQ, SDK, dependencies, hosts_run, read_rows


def source():
    bodies = {}
    for kind, setup in (
        ("Array", "var a = new int[3]; a[0] = 1; a[1] = 2; a[2] = 3;"),
        ("List", "var a = new System.Collections.Generic.List<int>(); a.Add(1); a.Add(2); a.Add(3);"),
    ):
        pre = setup + """
        int tests = 0, maps = 0;
        Func<int, bool> keep = n => { ++tests; GC.Collect(); return n != 2; };
        Func<int, int> map = n => { ++maps; return n + 1 + (x & 1); };
        """
        bodies[kind + "Same"] = pre + """var q = a.Where(keep).Where(n => n > 0).Where(keep)
                 .Select(map).Select(n => n * 2).Select(map);
        if (tests != 0 || maps != 0) return -100;
        a[0] = 3;
        int value = q.Sum();
        return tests * 10000 + maps * 100 + value;"""
        bodies[kind + "Mixed"] = pre + """var q = a.Select(map).Where(keep).Select(map).Where(keep)
                 .Where(n => n >= 3).Select(map).Select(n => n * 2).Where(keep);
        if (tests != 0 || maps != 0) return -101;
        int first = q.Sum();
        a[2] = 4;
        int last = q.Sum();
        return (tests << 22) ^ (maps << 15) ^ (first << 8) ^ last;"""
        bodies[kind + "Short"] = pre + """var q = a.Where(keep).Where(n => n > 0)
            .Select(map).Select(n => n + 1).Where(keep).Select(map);
        bool yes = q.Any(n => n > 3);
        return yes ? tests * 100 + maps : -102;"""
        bodies[kind + "Retry"] = pre + """int last = 0;
        var q = a.Select(map).Select(n => { if (++last == 2) throw new ArgumentException(); return n + 1; })
                 .Where(keep).Where(n => n > 0).Select(map);
        try { q.Sum(); return -103; }
        catch (ArgumentException) { a[1] = 1; }
        int total = q.Sum();
        return (tests << 20) ^ (maps << 12) ^ (last << 8) ^ total;"""
    bodies["Empty"] = """var a = new int[0];
        return a.Select(n => n + 1).Where(n => n > 0).Select(n => n * 2).Where(n => n < 0).Sum();"""
    bodies["Reentry"] = """var a = new int[2]; a[0] = 1; a[1] = 2;
        int calls = 0;
        return a.Where(n => n != 0).Where(n =>
        {
            ++calls;
            var b = new int[1]; b[0] = 5;
            return b.Select(v => v + 1).Select(v => v * 2).Where(v => v == 12).Sum() == 12;
        }).Select(n => n + calls).Sum();"""
    bodies["DepthLimit"] = """var a = new int[1]; a[0] = 1;
        Func<int, int> f = n => n + 1;
        var q = a.Select(f);
        for (int i = 1; i < 32; ++i) q = q.Select(f);
        return q.Sum();"""
    bodies["Rejected"] = bodies["DepthLimit"].replace("i < 32", "i < 33")
    return caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in bodies.items()})


def prepare(out):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    return build(out / "caller", "IteratorChain", source()[0],
                 "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")


def reference(out, fx, dll):
    result = run(out, "reference", ["dotnet", "exec", "--fx-version", "10.0.14", dll])
    require(result.returncode == 0 and Path(result.stderr.decode().strip()).samefile(fx / "System.Linq.dll"),
            "wrong 10.0.14 reference")
    rows = [row.split("\t") for row in result.stdout.decode().splitlines()]
    require([row[1] for row in rows] == source()[1] and
            all(row[0] == "SumCases" and len(row) == 7 for row in rows), "wrong reference rows")
    return {row[1]: list(map(int, row[2:])) for row in rows if row[1] not in PROBES}


def verify_limits(stdout, stderr, data):
    # The reference accepts all 33 Select calls. NovaCLR retains the existing
    # deferred-query limit and must reject only the last stage, before Sum.
    passed = [f"PASS SumCases::{name} {len(INPUTS)}" for name in data if name != "Rejected"]
    passed.append(f"NovaCLR priority methods={len(data)} rows={len(data) * len(INPUTS)} exceptions=0")
    require(stdout.decode().splitlines() == passed, "unexpected query status")
    expected = [f"SumCases::Rejected input={x} expected={v} actual=-2147483648 status=7"
                for x, v in zip(INPUTS, data["Rejected"], strict=True)]
    errors = stderr.decode().splitlines()
    require(len(errors) == 2 * len(expected) and errors[::2] == expected and
            all("deferred LINQ plan limit [IteratorChain.dll!SumCases.Rejected]" in row for row in errors[1::2]),
            "wrong plan limit")


def callback_order(name, x):
    # Each digit names the corresponding lambda in the C# method. An
    # exclamation mark denotes a throw before entering the next callback.
    if name.endswith("Same"):
        return "020131" + "0" + "020131"
    if name.endswith("Mixed"):
        return "".join("10" if n + 1 + (x & 1) == 2 else "10102130" for n in (1, 2, 3, 1, 2, 4))
    if name.endswith("Short"):
        return "0213014"
    if name.endswith("Retry"):
        return "1203112!" + "12031" * 3
    return {"Empty": "", "Reentry": "013452" * 2, "DepthLimit": "0" * 32, "Rejected": ""}[name]


def validate(raw, events, dll):
    from linked_events import parse_events

    roots = list(parse_events(events))
    require(not any(r[2] == "1002F" for r in raw), "native LINQ dispatch")
    require(all(f.row[1] == dll and f.row[5] in (LINQ, CORE) for f in roots), "foreign query root")
    entered = [r for r in events if r[-1] == "enter" and r[1] == dll and r[5] == LINQ]
    operands = {r[4] for r in entered}
    calls = [(r[4], r[5], r[1], r[3]) for r in raw if r[2] == "28" and r[3] in operands]
    require(calls == [(r[0], *r[2:5]) for r in entered], "wrong root order")
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in raw
             if r[0].startswith("System.Linq.Enumerable::") and r[2] in ("20000", "20001")]
    require(exits == [(r[0], r[2], r[3], r[6], "20000" if r[-1] == "return" else "20001")
                      for r in events if r[-1] in ("return", "unwind") and r[1] == dll and r[5] == LINQ],
            "wrong root outcome")
    require(Counter(r[6] for r in entered) == {"060000F1": 490, "06000145": 150, "0600010D": 75, "0600001E": 10},
            "wrong query calls")
    names = [n for n in source()[1] if n not in PROBES]
    callbacks = {name: "" for name in names}
    entries = Counter()
    services = Counter()
    failures = Counter()
    for index, row in enumerate(events):
        key, image, caller_token, site, operand, target, token, method, action = row
        name = key.split("::")[-1]
        if action == "enter":
            entries[target, token] += 1
            if token in ("06000560", "06000561"):
                predicate = token == "06000560"
                expected = "2B000142" if predicate else "2B00013B"
                owners = (("06000377", "06000386", "0600036B") if predicate else
                          ("060002BB", "060002CA", "06000391", "060003A3", "060003AF"))
                expected_site = "IL_0013" if caller_token in ("06000391", "060003A3", "060003AF") else "IL_000D"
                require(image == target == LINQ and caller_token in owners and operand == expected and
                        site == expected_site, "wrong combination call")
            if token in ("06000562", "06000564"):
                expected = ("06000560", "0A00065E") if token == "06000562" else ("06000561", "0A000663")
                require(image == target == LINQ and site == "IL_0000" and (caller_token, operand) == expected,
                        "wrong display class constructor")
        elif action == "service" and token in ("06001321", "06001322"):
            require(image == LINQ and target == CORE, "wrong Func owner")
            services[caller_token, site, operand, token] += 1
            if token == "06001322":
                child = events[index + 1]
                require(child[:5] == row[:5] and
                        ((child[-1] == "callback" and child[5] == dll) or
                         (child[-1] == "enter" and child[5] == LINQ and child[6] in ("06000563", "06000565"))),
                        "missing Invoke target")
        elif action == "callback":
            require(image == LINQ and target == dll and "::<" + name + ">b__" in method, "wrong user callback")
            callbacks[name] += method.rsplit("_", 1)[1]
        elif action == "callback-unwind":
            require((caller_token, site, operand) == ("06000565", "IL_0012", "0A000500"), "wrong callback throw")
            callbacks[name] += "!"
        elif action == "unwind":
            failures[token] += 1
    for name, actual in callbacks.items():
        require(actual == "".join(callback_order(name, x) for x in INPUTS), "wrong callback order " + name)
    expected = {
        "06000560": 55, "06000561": 375, "06000562": 55, "06000564": 375,   # combine and construct
        "06000563": 172, "06000565": 317,                                  # combined predicates and selectors
        "06000369": 92, "060003AE": 214, "06000367": 10, "060003AC": 30,    # move and clone on wrappers
        "06000368": 60, "060003AD": 120, "060001CC": 320,                  # wrapper and base disposal
    }
    require(all(entries[LINQ, k] == count for k, count in expected.items()), "wrong iterator lifecycle")
    require([entries[CORE, k] for k in ("0600A46F", "0600A48D", "0600A48F", "0600A490")] == [30, 30, 95, 75],
            "wrong list enumeration")
    expected = {("06000560", "IL_0019", "0A000662", "06001321"): 55,
                ("06000561", "IL_0019", "0A000667", "06001321"): 375,
                ("06000563", "IL_0007", "0A00027F", "06001322"): 172,
                ("06000563", "IL_0015", "0A00027F", "06001322"): 152,
                ("06000565", "IL_000D", "0A000298", "06001322"): 317,
                ("06000565", "IL_0012", "0A000500", "06001322"): 317}
    require({k: count for k, count in services.items() if k[0].startswith("0600056")} == expected,
            "wrong closure service site")
    require(failures == {"06000565": 10, "060002BA": 5, "060002C9": 5, "060003AE": 10,
                         "06000112": 10, "0600010D": 10}, "wrong unwind chain")
    return {"where": entries[LINQ, "06000145"], "select": entries[LINQ, "060000F1"],
            "combined_filters": entries[LINQ, "06000563"], "combined_maps": entries[LINQ, "06000565"],
            "callbacks": sum(r[-1] == "callback" for r in events), "unwinds": failures["06000565"]}


def compare(out, fx, hosts, dll):
    data = reference(out, fx, dll)
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    require(result.returncode == 1, "missing plan rejection")
    verify_limits(result.stdout, result.stderr, data)
    counts = validate(*map(read_rows, paths), digest(dll))
    print("PASS iterator chains", len(data) * len(INPUTS), json.dumps(counts))


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    output = args.out.resolve()
    compare(output, args.runtime.resolve(), args.hosts.resolve(), prepare(output))
