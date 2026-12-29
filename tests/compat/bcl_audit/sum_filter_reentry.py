"""Test Sum exception filters on the priority and audit hosts with .NET 10.0.14.

From the checkout root (Python 3.11+, SDK 10.0.403):
python -B tests/compat/bcl_audit/sum_filter_reentry.py --hosts BIN --runtime FX --out NEW
Use --case NestedWhen to isolate a filter reentering an already suspended fault site.
All five inputs must match Microsoft on both hosts. The audit must independently
match the callback, filter, checked addition and dispatch timeline.
"""
import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path.cwd() / "tests/compat/bcl_audit"))
sys.path.insert(0, str(Path.cwd() / "tools/compat/bcl_audit"))
from external_cases import build
from linked_events import parse_events
from migration import require
from sum_callbacks import cursor
from sum_cases import INPUTS, digest, run
from sum_il import PATCH, SDK
from sum_reentry import CORE, LINQ, SLOTS, SUM, TEMPLATE, exact, host_status, records, reject
from sum_trace import capture, checked_images

MOVE = "if (moves == 1) throw new ArgumentException();"
THROW = "if (moves >= 0) throw new InvalidOperationException();"
INNER = "if (moves == 1) SumPublic.Record(Enumerable.Sum(new int[] {first, 1}));"
MASK = "SumPublic.Record(Enumerable.Sum(new int[] {int.MaxValue, 1}));"
CASES = {
    "Normal": {},
    "InlineWhen": dict(move=MOVE),
    "InlineFault": dict(move=INNER, close=MASK),
    "TwoOverflow": dict(move="if (moves == 1) " + MASK, close=MASK),
    "FilterOnOverflow": dict(move=INNER),
    "FilterTwice": dict(move=INNER, close=MASK),
    "NestedWhen": dict(move=INNER, close=MASK),
    "DisposeFilter": dict(move=MOVE, close=THROW),
    "Move": dict(move=MOVE),
    "Double": dict(move=MOVE, close=THROW),
    "Reenter": dict(move=INNER),
    "ReenterMask": dict(move=INNER, close=THROW),
    "DisposeSum": dict(move=MOVE, close=MASK),
    "FilterFault": dict(move=MOVE),
    "FilterOverflow": dict(move=MOVE),
    "FilterCursor": dict(move=MOVE, close=THROW),
    "LocalFilter": dict(move="""if (moves == 1)
        {
            try { throw new ArgumentException(); }
            catch (ArgumentException) when (SumPublic.Check(7)) { SumPublic.Record(9); }
        }"""),
}


def source():
    types, methods, calls = [cursor("SmallCursor")], ["""public static bool Check(int n)
    {
        Record(4 + n);
        int value = Enumerable.Sum(new int[] {n, 1});
        Record(12);
        return value == n + 1;
    }
    public static bool TryCheck(int n)
    {
        Record(23);
        try { return Enumerable.Sum(new int[] {int.MaxValue, 1}) == n; }
        catch (OverflowException) when (Check(n)) { Record(24); return true; }
    }
    public static bool CursorCheck(int n)
    {
        Record(4 + n);
        int value = Enumerable.Sum(new SmallCursor(n));
        Record(12);
        return value == n + 1;
    }"""], []
    for name, hooks in CASES.items():
        types.append(cursor(name + "Cursor", **hooks))
        # Exercise both an ordinary predicate call and an inlined call on
        # the very frame that issued the suspended Sum.
        arg = {"InlineWhen": "Enumerable.Sum(new int[] {x, 1}) == x + 1",
               "FilterFault": "Check(int.MaxValue)", "FilterOverflow": "Check(x)",
               "FilterCursor": "CursorCheck(1)"}.get(name, "Check(1)")
        overflow = {"InlineFault": "Enumerable.Sum(new int[] {x, 1}) == x + 1",
                    "FilterOnOverflow": "Check(int.MaxValue)", "FilterTwice": "CursorCheck(3)",
                    "NestedWhen": "TryCheck(3)"}.get(name, "Check(3)")
        invalid = "TryCheck(2)" if name == "DisposeFilter" else "Check(2)"
        methods.append(f"""public static int {name}(int x)
    {{
        trace = 1;
        int value;
        try {{ value = Enumerable.Sum(new {name}Cursor(x)); }}
        catch (ArgumentException) when ({arg}) {{ Record(14); value = 1; }}
        catch (InvalidOperationException) when ({invalid}) {{ Record(15); value = 2; }}
        catch (OverflowException) when ({overflow}) {{ Record(16); value = 3; }}
        catch (ArgumentException) {{ Record(17); value = 4; }}
        catch (OverflowException) {{ Record(18); value = 5; }}
        return unchecked(trace * 73 + value);
    }}""")
        calls.append(f"Print(nameof({name}), {name});")
    return TEMPLATE.format(types="\n\n".join(types), methods="\n\n    ".join(methods),
                           calls="\n        ".join(calls))


PUBLIC, ENUMERABLE, SPAN, ADD = "0600010D", "06000112", "06000113", "0600167F"
ADDITION = ("System.Int32::System.Numerics.IAdditionOperators"
            "<System.Int32,System.Int32,System.Int32>.op_CheckedAddition")
SERVICES = {
    "O": "System.Collections.Generic.IEnumerable`1::GetEnumerator",
    "M": "System.Collections.IEnumerator::MoveNext",
    "R": "System.Collections.Generic.IEnumerator`1::get_Current",
    "D": "System.IDisposable::Dispose",
}


def expected(name, dll, methods, sites):
    """Predict observable boundaries from the two-element sources and the C# catch clauses."""
    events, dispatch = [], []
    entry = "SumPublic::" + name
    owner = name + "Cursor"
    fault = (entry, CORE, ADD, "IL_0002", "00000000", CORE, ADD, ADDITION)
    generic = (entry, LINQ, PUBLIC, "IL_0001", "2B0000CE", LINQ, ENUMERABLE, SUM)
    span = (entry, LINQ, ENUMERABLE, "IL_0015", "2B000010", LINQ, SPAN, SUM)

    def root(caller, *, array=False, failed=False, body=None, ordinal=0):
        pc, member = sites[caller][ordinal]
        token = methods[caller]
        edge = (entry, dll, token, pc, member, LINQ, PUBLIC, SUM)
        dispatch.append((caller, pc, "28", member, entry, token))
        events.extend([(*edge, "enter"), (*generic, "enter")])
        result = "unwind" if failed else "return"
        if array:
            events.append((*span, "enter"))
            add(True)
            add(True, failed, body)
            events.append((*span, result))
        elif body:
            body()
        events.extend([(*generic, result), (*edge, result)])
        dispatch.append((SUM, pc, "20001" if failed else "20000", PUBLIC, entry, token))

    def add(array, failed=False, search=None):
        method, pc = (SPAN, "IL_00D6") if array else (ENUMERABLE, "IL_0044")
        edge = (entry, LINQ, method, pc, "0A00005F", CORE, ADD, ADDITION)
        events.append((*edge, "enter"))
        if failed:
            events.append((*fault, "throw"))
            if search:
                search()
        events.append((*edge, "unwind" if failed else "return"))

    def callback(slot, *, source=owner, failed=False, body=None):
        pc, member, token, suffix = SLOTS[slot]
        caller = (entry, LINQ, ENUMERABLE, pc, member)
        events.append((*caller, CORE, token, SERVICES[slot], "service"))
        label = source + "::" + suffix
        edge = (*caller, dll, methods[label], label)
        # Each cursor member starts with Record(slot). Check that call in
        # dispatch.tsv as well as the service and user target in managed.tsv.
        dispatch.append((label, "IL_0001", "28", methods["SumPublic::Record"], entry, methods[label]))
        events.append((*edge, "callback"))
        if body:
            body()
        events.append((*edge, "callback-unwind" if failed else "callback-return"))

    def check(failed=False):
        root("SumPublic::Check", array=True, failed=failed)

    def small():
        for slot in "OMRMRMD":
            callback(slot, source="SmallCursor")
            if slot == "R":
                add(False)

    def search(predicate):
        events.append((*fault, "suspend"))
        if predicate:
            predicate()
        events.append((*fault, "resume"))

    def try_check():
        root("SumPublic::TryCheck", array=True, failed=True, body=lambda: search(check))

    def overflow():
        # Roslyn emits one filter per when clause. The first two fail their
        # isinst test, so only the third invokes the predicate for overflow.
        search(None)
        search(None)
        if name == "NestedWhen":
            search(try_check)
        elif name == "InlineFault":
            search(lambda: root(entry, array=True, failed=maximum, ordinal=1))
        elif name == "FilterTwice":
            search(lambda: root("SumPublic::CursorCheck", body=small))
        else:
            search(lambda: check(name == "FilterOnOverflow"))

    def move():
        if name == "LocalFilter":
            check()
        elif name == "InlineWhen":
            root(entry, array=True, failed=maximum, ordinal=1)
        elif name == "FilterCursor":
            root("SumPublic::CursorCheck", body=small)
        elif move_hook == MOVE:
            check(name == "FilterFault" or (name == "FilterOverflow" and maximum))
        elif move_hook:
            root(owner + "::MoveNext", array=True, failed=move_failed, body=overflow)

    def dispose():
        if close_hook == MASK:
            root(owner + "::Dispose", array=True, failed=True, body=overflow)
        elif close_hook == THROW:
            if name == "DisposeFilter":
                try_check()
            else:
                check()

    def outer():
        callback("O")
        callback("M", failed=move_failed, body=move)
        if not move_failed:
            callback("R")
            add(False)
            callback("M")
            callback("R")
            add(False, maximum, overflow)
            if not maximum:
                callback("M")
        callback("D", failed=bool(close_hook), body=dispose)

    move_hook, close_hook = CASES[name].get("move"), CASES[name].get("close")
    for x in INPUTS:
        maximum = x == 2147483647
        move_failed = move_hook == MOVE or name == "TwoOverflow" or (move_hook == INNER and maximum)
        root(entry, failed=bool(move_failed or maximum or close_hook), body=outer)
    return dispatch, events


def boundaries(events):
    for row in events:
        if (row[-1] in ("throw", "rethrow", "suspend", "resume") or row[-1].startswith("callback")
                or (row[-1] == "service" and row[2] == ENUMERABLE)
                or (row[5] == LINQ and row[6] in (PUBLIC, ENUMERABLE, SPAN))
                or (row[5] == CORE and row[6] == ADD)):
            yield row


def parse(events):
    return [(*frame.row, frame.outcome) for frame in parse_events(events)]


def negative(events, observed, wanted, calls, dispatch):
    # Retain the same aggregate counts in corruption cases where a count-based
    # checker would miss incorrect ownership or a replaced first-phase result.
    reject(parse, events[:-1])
    last = next(i for i, row in enumerate(events) if row[-1].startswith("callback-"))
    reject(parse, events[:last] + events[last + 1:])
    first = next(i for i, row in enumerate(events) if row[-1] == "callback")
    reject(parse, events[:first - 1] + events[first:])
    broken = observed.copy()
    i = next(i for i, row in enumerate(broken) if row[-1] == "service")
    broken[i] = (*broken[i][:6], "0600FFFF", *broken[i][7:])
    reject(exact, broken, wanted, "wrong service target")
    broken = observed.copy()
    i = next(i for i, row in enumerate(broken) if row[-1].startswith("callback-"))
    broken[i] = (*broken[i][:-1], "callback-unwind")
    reject(exact, broken, wanted, "false callback fault")
    # The same MethodDef token can also identify an unrelated BCL method.
    target = events[first][5:7]
    broken = [(*row[:6], "0600FFFF", *row[7:]) if row[5:7] == target else row for row in events]
    parse(broken)
    reject(exact, list(boundaries(broken)), wanted, "wrong callback MethodDef")
    broken = calls.copy()
    broken[0] = (broken[0][0], "IL_FFFF", *broken[0][2:])
    reject(exact, broken, dispatch, "wrong dispatch site")
    i = next(i for i, row in enumerate(calls) if row[0] == events[first][7])
    reject(exact, calls[:i] + calls[i + 1:], dispatch, "missing callback in dispatch")
    owner = events[first][7].split("::")[0]
    move = next(i for i, row in enumerate(calls) if row[0] == owner + "::MoveNext")
    close = next(i for i, row in enumerate(calls) if row[0] == owner + "::Dispose")
    broken = calls.copy()
    broken[move], broken[close] = broken[close], broken[move]
    reject(exact, broken, dispatch, "misordered callback dispatch")
    broken = calls.copy()
    broken[-1] = (*broken[-1][:2], "20000" if broken[-1][2] == "20001" else "20001", *broken[-1][3:])
    reject(exact, broken, dispatch, "wrong dispatch outcome")
    if any(row[-1] == "resume" for row in events):
        i = next(i for i, row in enumerate(events) if row[-1] == "resume")
        reject(parse, events[:i] + events[i + 1:])
        # Erasing both markers can leave a balanced, parseable stream.
        i = next(i for i, row in enumerate(observed) if row[-1] == "suspend")
        j = next(j for j, row in enumerate(observed) if row[-1] == "resume")
        reject(exact, observed[:i] + observed[i + 1:j] + observed[j + 1:], wanted, "missing search")


def inspect(out, name, dll, methods, sites, item):
    raw = records(out / (name + ".dispatch.tsv"))
    events = records(out / (name + ".managed.tsv"))
    require(all(len(r) == 6 for r in raw) and all(len(r) == 9 for r in events), "invalid event width")
    dispatch, wanted = expected(name, dll, methods, sites)
    member = sites["SumPublic::" + name][0][1]
    calls = [r for r in raw if r[3] == member or r[2] in ("20000", "20001")
             or (r[0].split("::")[0].endswith("Cursor") and r[1] == "IL_0001"
                 and r[3] == methods["SumPublic::Record"])]
    exact(calls, dispatch, "Sum dispatch")
    require(not any(r[2:4] == ("1002F", "00000006") for r in raw), "native Sum fallback")
    exits = [r for r in wanted if r[6] == PUBLIC and r[-1] in ("return", "unwind")]
    exact(parse(events), exits, "root completion")
    observed = list(boundaries(events))
    exact(observed, wanted, "filter and callback order")
    negative(events, observed, wanted, calls, dispatch)
    item["roots"] = len(exits)
    item["unwind"] = sum(row[-1] == "unwind" for row in exits)
    for kind in ("callback", "callback-unwind", "throw", "suspend"):
        item[kind] = sum(row[-1] == kind for row in observed)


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
            require(kind == "site" and len(data) == 2, "bad Sum site")
            sites.setdefault(caller, []).append(tuple(data))
    require(len({raw for calls in sites.values() for _, raw in calls}) == 1, "unexpected Sum signatures")
    for caller, calls in sites.items():
        inline = caller in ("SumPublic::InlineWhen", "SumPublic::InlineFault")
        require(len(calls) == (2 if inline else 1) and calls == sorted(set(calls)), "ambiguous sites")
    cases = {}
    for name, line in zip(CASES, oracle.stdout.decode("ascii").splitlines(), strict=True):
        owner, key, *values = line.split("\t")
        require((owner, key) == ("SumPublic", name) and len(values) == len(INPUTS), "oracle rows")
        cases[name] = list(map(int, values))
        (out / (name + ".tsv")).write_text(line + "\n", encoding="utf8")
    require(cases["Move"] != cases["Double"] and cases["Move"] != cases["FilterFault"]
            and cases["FilterFault"][-1] == cases["FilterOverflow"][-1], "missing filter contrast")
    return methods, sites, cases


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
            item["host"] = "match"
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
    parser.add_argument("--case", choices=CASES)
    opts = parser.parse_args()
    return run_all(opts.out.resolve(), opts.hosts.resolve(), opts.runtime.resolve(), opts.case)


if __name__ == "__main__":
    raise SystemExit(main())

