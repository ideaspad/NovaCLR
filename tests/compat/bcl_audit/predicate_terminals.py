"""Check Enumerable.All<int> and Count<int> with a predicate in both priority hosts."""
import argparse
import json
from pathlib import Path

from external_cases import build
from migration import require
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import LINQ, SDK, dependencies, hosts_run, read_rows, verify_host
from linked_events import LinkedEvent, LinkedFrame, parse_events


TOKENS = {"All": "0600001F", "Count": "0600004B"}


def source():
    methods = {}
    for name in TOKENS:
        result = "value ? 1 : 0" if name == "All" else "value"
        for shape, setup in (
            ("Array", "var a = new int[3]; a[0] = 2; a[1] = x; a[2] = 4;"),
            ("List", "var a = new System.Collections.Generic.List<int>(); a.Add(2); a.Add(x); a.Add(4);"),
            ("Empty", "var a = new int[0];"),
            ("Cursor", "var a = Enumerable.Range(2, 3);"),
        ):
            methods[name + shape] = f"""{setup}
        int calls = 0;
        var value = a.{name}(n => {{ ++calls; return (n & 1) == 0; }});
        return calls * 10 + ({result});"""
        for suffix, setup in (("Retry", "var a = new int[3]; a[1] = x;"),
                              ("CursorRetry", "var a = Enumerable.Range(2, 3);")):
            methods[name + suffix] = f"""int calls = 0;
        {setup}
        Func<int, bool> match = n =>
        {{
            if (++calls == 2) throw new FormatException();
            return (n & 1) == 0;
        }};
        try {{ a.{name}(match); return -101; }}
        catch (FormatException) {{ }}
        var value = a.{name}(match);
        return calls * 10 + ({result});"""
        for bad, seq, expected in (("Both", "((int[])null)", "source"), ("Predicate", "new int[0]", "predicate")):
            methods[name + bad] = f"""try {{ {seq}.{name}((Func<int, bool>)null); return -102; }}
        catch (ArgumentNullException e) {{ return e.ParamName == "{expected}" ? 7 : -103; }}"""
    return caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})


def verify_paths(data, dispatch, managed, image):
    targets = {"System.Linq.Enumerable::" + name for name in TOKENS}
    calls = [f for f in parse_events(managed) if isinstance(f, LinkedFrame) and f.row[7] in targets]
    members = {f.row[4] for f in calls}
    require(len(members) == len(TOKENS), "missing predicate overload")
    actual = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    require(actual == [(f.row[0], f.row[2], f.row[3], f.row[4]) for f in calls], "unmatched call site")
    require(not any(r[2] == "1002F" and r[3] in ("0000001B", "0000001E") for r in dispatch),
            "native predicate terminal")
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in dispatch if r[0] in targets and r[2] in ("20000", "20001")]
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in calls], "unmatched terminal return")
    pending = iter(calls)
    for name, values in data.items():
        method = next(k for k in TOKENS if name.startswith(k))
        for value in values:
            for retry in ([True, False] if name.endswith("Retry") else [False]):
                frame = next(pending)
                row = frame.row
                null = name.endswith(("Both", "Predicate"))
                require(row[:2] == ("SumCases::" + name, image) and row[4].startswith("2B") and
                        row[5:] == (LINQ, TOKENS[method], "System.Linq.Enumerable::" + method), name)
                require(frame.outcome == ("unwind" if retry or null else "return"), name + " result")
                first = frame.children[0]
                if null:
                    require(isinstance(first, LinkedFrame) and len(frame.children) == 1 and
                            first.row[5:7] == (LINQ, "06000555") and first.outcome == "unwind", name)
                    continue
                site = "IL_0017" if method == "All" else "IL_0019"
                require(isinstance(first, LinkedFrame) and first.outcome == "return" and
                        first.row[3:7] == (site, "2B000009", LINQ, "06000062"), name + " TryGetSpan")
                callbacks = [c for c in frame.children if isinstance(c, LinkedEvent) and c.event == "callback"]
                before = 2 if name.endswith("Retry") else 0
                require(len(callbacks) == (2 if retry else value // 10 - before) and
                        all(c.row[5] == image for c in callbacks), name + " predicate calls")
                dispose = [c for c in frame.children if c.row[7] == "System.IDisposable::Dispose"]
                require(len(dispose) == int("Cursor" in name), name + " finally")
    require(next(pending, None) is None, "unexpected terminal")
    return len(calls)


def check(out, runtime, hosts, dll, names):
    reference = oracle(out, "reference", dll, names, runtime / "System.Linq.dll")
    data = {name: values for name, values in reference.items() if name not in PROBES}
    images = dependencies(runtime)
    result, traces = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    calls = verify_paths(data, *map(read_rows, traces), digest(dll))
    arrays = {name: data[name] for name in ("AllArray", "CountArray")}
    missing = [p for p in images if p.name != "System.Private.CoreLib.dll"]
    rejected, paths = hosts_run(out / "no-core", hosts, dll, missing, arrays)
    verify_host(rejected, arrays, arrays, 5)
    require(not any(map(read_rows, paths)), "executed without CoreLib")
    print(f"PASS predicate terminals rows={len(data) * len(INPUTS)} linked={calls} "
          f"rejected={len(arrays) * len(INPUTS)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, names = source()
    dll = build(out / "caller", "Predicates", code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    check(out, args.runtime.resolve(), args.hosts.resolve(), dll, names)


if __name__ == "__main__":
    main()
