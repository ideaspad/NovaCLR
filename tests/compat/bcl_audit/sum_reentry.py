"""Compare reentrant Sum for user cursors, including nested overflow and depth.

From the checkout root with Python 3.11+, SDK 10.0.403 and FX 10.0.14:
python -B tests/compat/bcl_audit/sum_reentry.py --hosts BIN --runtime FX --out NEW
Exit 0 requires both hosts to agree with .NET, controlled status 7 at the budget
boundary and complete paired dispatch, managed and callback event streams.
Use --case Direct for a minimal reentry or --case Depth21 for the first budget rejection.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path.cwd() / "tests/compat/bcl_audit"))
sys.path.insert(0, str(Path.cwd() / "tools/compat/bcl_audit"))
from external_cases import build
from linked_events import parse_events
from sum_il import IMAGES
from migration import require
from sum_callbacks import cursor
from sum_cases import INPUTS, digest, run
from sum_il import PATCH, SDK
from sum_trace import capture, checked_images

TEMPLATE = """using System;
using System.Collections;
using System.Collections.Generic;
using System.Linq;

{types}

public static class SumPublic
{{
    static int trace;
    public static void Record(int code) => trace = unchecked(trace * 31 + 1 + code);

    public static int Fold(int x) => Enumerable.Sum(new int[] {{ x, 1 }});

    {methods}

    static void Print(string name, Func<int,int> f)
    {{
        Console.Write("SumPublic\\t" + name);
        foreach (int x in new int[] {{0, 1, -1, int.MinValue, int.MaxValue}})
            Console.Write("\\t" + f(x));
        Console.WriteLine();
    }}

    public static void Main()
    {{
        Console.Error.WriteLine(Environment.Version);
        Console.Error.WriteLine(typeof(Enumerable).Assembly.Location);
        Console.Error.WriteLine(typeof(int).Assembly.Location);
        var sum = typeof(Enumerable).GetMethod("Sum", new[] {{ typeof(IEnumerable<int>) }});
        if (sum.MetadataToken != 0x0600010D) throw new Exception();
        foreach (var t in typeof(SumPublic).Assembly.GetTypes())
        foreach (var m in t.GetMethods())
        {{
            if (m.DeclaringType != t || !(t == typeof(SumPublic) || t.Name.EndsWith("Cursor"))) continue;
            Console.Error.WriteLine($"method\\t{{t.Name}}::{{m.Name}}\\t{{m.MetadataToken:X8}}");
            var il = m.GetMethodBody().GetILAsByteArray();
            for (int i = 0; i + 4 < il.Length; i++)
            {{
                if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
                int raw = BitConverter.ToInt32(il, i + 1);
                if (m.Module.ResolveMethod(raw) == sum)
                    Console.Error.WriteLine($"site\\t{{t.Name}}::{{m.Name}}\\tIL_{{i:X4}}\\t{{raw:X8}}");
            }}
        }}
        {calls}
    }}
}}
"""

DIRECT = "if (moves == 1) return Enumerable.Sum(new int[] { first, 1 });"
INDIRECT = """if (moves == 1)
            {
                var apply = new Func<int,int>(SumPublic.Fold);
                return apply(first);
            }"""
CAUGHT = """if (moves == 1)
            {
                try { return Enumerable.Sum(new int[] {first, 1}); }
                catch (OverflowException) { SumPublic.Record(7); return 17; }
            }"""
CASES = {
    "Control": {},
    "Direct": dict(read=DIRECT),
    "Delegated": dict(read=INDIRECT),
    "Caught": dict(read=CAUGHT),
    "DelegateCaught": dict(read=CAUGHT.replace("Enumerable.Sum(new int[] {first, 1})",
                                               "new Func<int,int>(SumPublic.Fold)(first)")),
    "OnOpen": dict(start="SumPublic.Record(Enumerable.Sum(new int[] {first, 1}));"),
    "Propagate": dict(read="if (moves == 1) return Enumerable.Sum(new ControlCursor(first));"),
    "Triple": dict(read="if (moves == 1) return Enumerable.Sum(new DirectCursor(first));"),
    "OnMove": dict(move="if (moves == 1) SumPublic.Record(Enumerable.Sum(new int[] {first, 1}));"),
    "OnDispose": dict(close="SumPublic.Record(Enumerable.Sum(new int[] {first, 1}));"),
}


DEPTHS = (4, 20, 21, 22)


def source():
    types, methods, calls = [], [], []
    for name, hooks in CASES.items():
        types.append(cursor(name + "Cursor", **hooks))
        methods.append(f"""public static int {name}(int x)
    {{
        trace = 1;
        int value;
        try {{ value = Enumerable.Sum(new {name}Cursor(x)); }}
        catch (OverflowException) {{ Record(8); value = -37; }}
        return unchecked(trace * 73 + value);
    }}""")
        calls.append(f"Print(nameof({name}), {name});")
    deep = cursor("DeepCursor", read="""if (moves == 1 && first > 0)
                return Enumerable.Sum(new DeepCursor(first - 1));""")
    types.append(deep)
    for n in DEPTHS:
        name = "Depth" + str(n)
        methods.append(f"""public static int {name}(int x)
    {{
        trace = 1;
        return unchecked(Enumerable.Sum(new DeepCursor({n - 1})) + x);
    }}""")
        calls.append(f"Print(nameof({name}), {name});")
    return TEMPLATE.format(types="\n\n".join(types), methods="\n\n    ".join(methods),
                           calls="\n        ".join(calls))


# Fixed Windows x64 10.0.14 service sites in System.Linq!06000112.
SLOTS = {
    "O": ("IL_0028", "0A000043", "0600A411", "GetEnumerator"),
    "M": ("IL_0051", "0A000026", "0600A147", "MoveNext"),
    "R": ("IL_0031", "0A000044", "0600A412", "get_Current"),
    "D": ("IL_005E", "0A000027", "060015A4", "Dispose"),
}


def expected(name, dll, methods, sites):
    """Build call and callback boundaries from the generated cursor contracts."""
    entry = "SumPublic::" + name
    depth = int(name[5:]) if name.startswith("Depth") else 1
    limited = depth > 20
    managed, dispatch = [], []

    def visit(caller, cursor_name, fault, remaining):
        pc, member = sites[caller]
        token = methods[caller]
        edge = (entry, dll, token, pc, member, LINQ, "0600010D", SUM)
        dispatch.append((caller, pc, "28", member, entry, token))
        managed.append((*edge, "enter"))
        caught = cursor_name in ("Caught", "DelegateCaught")
        unwind = limited or (fault and not caught)
        if cursor_name is not None:
            cursor_type = cursor_name + "Cursor"
            point = {"OnOpen": "O", "OnMove": "M", "OnDispose": "D"}.get(cursor_name, "R")
            nested = cursor_name != "Control" and (cursor_name != "Deep" or remaining > 1)
            order = "OMRMRMD"
            if limited:
                # A budget stop is terminal, outside the managed finally path.
                order = "O" if remaining == depth - 20 else "OMR"
            elif unwind:
                order = {"OnOpen": "O", "OnMove": "OMD", "Control": "OMRMRD",
                         "OnDispose": "OMRMRD"}.get(cursor_name, "OMRD")
            for slot in order:
                il, raw, service, suffix = SLOTS[slot]
                callback = cursor_type + "::" + suffix
                origin = (entry, LINQ, "06000112", il, raw)
                edge_cb = (*origin, dll, methods[callback], callback)
                managed.append((*origin, CORE, service, "service"))
                managed.append((*edge_cb, "callback"))
                failing = limited and remaining == depth - 20
                if nested and slot == point:
                    nested = False
                    target = {"Triple": "Direct", "Propagate": "Control", "Deep": "Deep"}.get(cursor_name)
                    source_name = "SumPublic::Fold" if cursor_name.startswith("Delegate") else callback
                    visit(source_name, target, fault, remaining - 1)
                    failing = unwind
                managed.append((*edge_cb, "callback-unwind" if failing else "callback-return"))
        managed.append((*edge, "unwind" if unwind else "return"))
        dispatch.append((SUM, pc, "20001" if unwind else "20000", "0600010D", entry, token))

    for x in INPUTS:
        visit(entry, "Deep" if name.startswith("Depth") else name, depth == 1 and x == 2147483647, depth)
    return dispatch, managed


def records(path):
    return [tuple(s.split("\t")) for s in path.read_text(encoding="utf8").splitlines()]


def check_pairing(events):
    stack = []
    maximum = 0
    roots = peak_roots = 0
    for i, row in enumerate(events, 1):
        require(len(row) == 9, f"bad event width {i}")
        event = row[-1]
        if stack and event in ("enter", "callback", "service", "throw"):
            parent, role = stack[-1]
            if role == "callback":
                require(event == "enter" and row[0:2] == (parent[0], parent[5]), f"detached root {i}")
            else:
                require(row[:3] == (parent[0], parent[5], parent[6]), f"wrong caller {i}")
        if not stack:
            require(event == "enter" and row[5:7] == (LINQ, "0600010D"), f"orphan call {i}")
        if event == "callback":
            service = events[i - 2]
            require(service[-1] == "service" and service[:5] == row[:5], f"detached callback {i}")
        if row[5:7] == (LINQ, "0600010D"):
            roots += 1 if event == "enter" else -1
            peak_roots = max(peak_roots, roots)
        if event in ("enter", "callback"):
            stack.append((row[:-1], event))
            maximum = max(maximum, len(stack))
        elif event in ("return", "unwind", "callback-return", "callback-unwind"):
            start = "callback" if event.startswith("callback-") else "enter"
            require(stack and stack.pop() == (row[:-1], start), f"mismatched exit {i}")
        else:
            require(stack and event in ("service", "throw"), f"unexpected {event} at {i}")
    require(not stack, "dangling activation")
    return maximum, peak_roots


def boundaries(events):
    result = []
    for row in events:
        if row[-1] == "service" and row[2] == "06000112" and row[6] in {s[2] for s in SLOTS.values()}:
            result.append((*row[:7], "service"))
        elif row[-1].startswith("callback") or (row[5] == LINQ and row[6] == "0600010D"):
            result.append(row)
    return result


def exact(actual, wanted, label):
    require(len(actual) == len(wanted), f"{label}: {len(actual)} rows, expected {len(wanted)}")
    for i, (found, expected_row) in enumerate(zip(actual, wanted), 1):
        require(found == expected_row, f"{label} row {i}: got {found}, expected {expected_row}")


def inspect(out, name, dll, methods, sites, item):
    raw = records(out / (name + ".dispatch.tsv"))
    events = records(out / (name + ".managed.tsv"))
    detail = Counter(r[8] for r in events if r[6] == "0600010D")
    item["sum"] = dict(detail)
    item["callbacks"] = sum(r[-1] == "callback" for r in events)
    item["peak_frames"], item["peak_sums"] = check_pairing(events)
    expected_dispatch, expected_events = expected(name, dll, methods, sites)
    member = sites["SumPublic::" + name][1]
    calls = [r for r in raw if r[3] == member or r[2] in ("20000", "20001")]
    exact(calls, expected_dispatch, "dispatch")
    require(not any(r[2:4] == ("1002F", "00000006") for r in raw), "native Sum fallback")
    if "Delegate" in name:
        require(sum(r[2:4] == ("1000A", "00000000") for r in raw) == 5, "missing delegate invokes")
    physical = [r for r in events if r[-1] == "throw"]
    expected_throws = 0 if name.startswith("Depth") else 2 if name == "OnDispose" else 1
    require(len(physical) == expected_throws and
            all(r[1:4] == (CORE, "0600167F", "IL_0002") for r in physical), "wrong overflow site")
    item["physical_throws"] = len(physical)
    parsed = list(parse_events(events))
    exits = [(*f.row, f.outcome) for f in parsed]
    exact(exits, [r for r in expected_events if r[-1] in ("return", "unwind")], "root exit order")
    exact(boundaries(events), expected_events, "callback boundaries")
    counterexamples(events, expected_events, calls, expected_dispatch)


def reject(check, *args):
    try:
        check(*args)
    except ValueError:
        return
    raise AssertionError(f"accepted damaged {check.__name__}")


def counterexamples(events, wanted, calls, dispatch):
    # Mutate only copies. Preserve all root counts in the wrong-site and
    # wrong-outcome controls: balanced frames alone are not sufficient.
    first = next(i for i, event in enumerate(events) if event[-1] == "callback")
    close = next(i for i, event in enumerate(events) if event[-1].startswith("callback-"))
    reject(check_pairing, events[:-1])
    reject(check_pairing, events[:close] + events[close + 1:])
    reject(check_pairing, events[:first - 1] + events[first:])
    wrong = events.copy()
    wrong[close] = (*wrong[close][:-1], "callback-return" if wrong[close][-1] == "callback-unwind"
                    else "callback-unwind")
    reject(exact, boundaries(wrong), wanted, "callback outcome")
    wrong = [(*r[:6], "0600FFFF", *r[7:]) if r[-1].startswith("callback") else r for r in events]
    check_pairing(wrong)
    reject(exact, boundaries(wrong), wanted, "callback MethodDef")
    changed = [*calls[:-1], (calls[-1][0], "IL_FFFF", *calls[-1][2:])]
    reject(exact, changed, dispatch, "dispatch site")


LINQ = IMAGES["System.Linq.dll"]
CORE = IMAGES["System.Private.CoreLib.dll"]
SUM = "System.Linq.Enumerable::Sum"
CASES_ORDER = [*CASES, *["Depth" + str(n) for n in DEPTHS]]


def reference(out, dll, runtime):
    oracle = run(out, "reference", ["dotnet", "exec", "--fx-version", PATCH, dll])
    require(oracle.returncode == 0, "reference failure")
    version, linq, core, *metadata = oracle.stderr.decode("utf8").splitlines()
    require(version == PATCH and Path(linq).samefile(runtime / "System.Linq.dll") and
            Path(core).samefile(runtime / "System.Private.CoreLib.dll"), "wrong reference")
    methods, sites = {}, {}
    for line in metadata:
        kind, caller, *data = line.split("\t")
        if kind == "method":
            require(caller not in methods and len(data) == 1, "ambiguous method")
            methods[caller] = data[0]
        else:
            require(kind == "site" and caller not in sites and len(data) == 2, "ambiguous Sum site")
            sites[caller] = tuple(data)
    require(len({raw for _, raw in sites.values()}) == 1, "unexpected Sum signatures")
    cases = {}
    for name, line in zip(CASES_ORDER, oracle.stdout.decode("ascii").splitlines(), strict=True):
        owner, key, *values = line.split("\t")
        require((owner, key) == ("SumPublic", name) and len(values) == len(INPUTS), "oracle rows")
        cases[name] = list(map(int, values))
        (out / (name + ".tsv")).write_text(line + "\n", encoding="utf8")
    require(cases["Direct"] == cases["Delegated"] and cases["Caught"] == cases["DelegateCaught"]
            and cases["Caught"][-1] != cases["Direct"][-1], "missing delegate or exception contrast")
    return methods, sites, cases


def host_status(name, result, methods, values):
    report = "NovaCLR priority methods=1 rows=5 exceptions=0"
    if name not in ("Depth21", "Depth22"):
        require(result.returncode == 0 and not result.stderr and result.stdout.decode("ascii").splitlines()
                == [f"PASS SumPublic::{name} 5", report], "ordinary result mismatch")
        return
    # The depth limit is a resource failure at the call to Record in GetEnumerator,
    # not a managed exception. The reference VM itself can complete these cases.
    method = methods["DeepCursor::GetEnumerator"]
    errors = []
    for x, value in zip(INPUTS, values):
        errors += [f"SumPublic::{name} input={x} expected={value} actual=-2147483648 status=7",
                   f"  invoke: 0x{method} IL_0001: call depth limit [CallbackSum.dll!DeepCursor.GetEnumerator]"]
    require(result.returncode == 1 and result.stdout.decode("ascii").splitlines() == [report] and
            result.stderr.decode("ascii").splitlines() == errors, "wrong depth rejection")


def run_all(out, hosts, runtime, selected):
    images = checked_images(runtime)
    plain, audit = [hosts / (n + ".exe") for n in ("priority_plain", "bcl_audit_host")]
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf8")
    dll = build(out / "caller", "CallbackSum", source(),
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    paths = (dll, plain, audit, *images)
    hashes = {p.name: digest(p) for p in paths}
    (out / "inputs.json").write_text(json.dumps(hashes, indent=2), encoding="utf8")
    methods, sites, cases = reference(out, dll, runtime)
    results = {}
    for name, values in cases.items():
        if selected and name != selected:
            continue
        item = results[name] = {}
        try:
            result = capture(out, name, plain, audit, images, dll, out / (name + ".tsv"))
            item["exit"] = result.returncode
            host_status(name, result, methods, values)
            item["host"] = "limit" if result.returncode else "match"
            inspect(out, name, hashes[dll.name], methods, sites, item)
        except (OSError, ValueError) as error:
            item["error"] = str(error)
        print(name, item, flush=True)
    require(hashes == {p.name: digest(p) for p in paths}, "input drift")
    (out / "summary.json").write_text(json.dumps(results, indent=2), encoding="utf8")
    return int(any("error" in item for item in results.values()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("hosts", "runtime", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--case", choices=CASES_ORDER)
    opts = parser.parse_args()
    return run_all(opts.out.resolve(), opts.hosts.resolve(), opts.runtime.resolve(), opts.case)


if __name__ == "__main__":
    raise SystemExit(main())
