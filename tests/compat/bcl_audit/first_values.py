"""Check the three Int32 First overloads without a predicate and their early exits."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))

from element_at_index import child
from linked_events import LinkedEvent, LinkedFrame, parse_events
from list_endpoint_values import check_error
from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


ROOTS = {"First": "06000069", "Default": "0600006B", "Explicit": "0600006C"}
CURSOR = """
sealed class Cursor : IEnumerable<int>, IEnumerator<int>
{
    readonly int first, mode;
    public int Opens, Moves, Reads, Closes;
    public Cursor(int x, int mode) { first = x; this.mode = mode; }
    public IEnumerator<int> GetEnumerator() { ++Opens; return this; }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool MoveNext()
    {
        if (++Moves > 1 || mode == 2) throw new FormatException();
        return mode != 1;
    }
    public int Current
    {
        get
        {
            ++Reads;
            GC.Collect();
            if (mode == 3 || mode == 5) throw new FormatException();
            return first;
        }
    }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose()
    {
        ++Closes;
        if (mode == 4 || mode == 5) throw new ArgumentException();
    }
}
"""
MODES = ("Hit", "Empty", "Move", "Read", "Close", "Replace")


def source():
    methods = {}
    for kind in ROOTS:
        member = "First" if kind == "First" else "FirstOrDefault"
        call = f"q.{member}({'~x' if kind == 'Explicit' else ''})"
        for label, create in (("Array", "new int[] { x, ~x }"), ("List", "new List<int> { x, ~x }"),
                              ("ArrayEmpty", "new int[0]"), ("ListEmpty", "new List<int>()")):
            setup = f"var q = {create};"
            body = f"return {call};"
            if label.endswith("Empty") and kind == "First":
                body = f"""try {{ {call}; return -101; }}
        catch (InvalidOperationException e) {{ return e.Message.Length; }}"""
            methods[kind + label] = setup + "\n        " + body
        for label, interface in (("Interface", "IList<int>"), ("ReadOnly", "IReadOnlyList<int>")):
            methods[kind + label] = f"""{interface} q = new List<int> {{ x, ~x }};
        if (q[0] != x) return -102;
        return {call};"""
        methods[kind + "Null"] = f"""IEnumerable<int> q = null;
        try {{ {call}; return -103; }}
        catch (ArgumentNullException e) {{ return e.ParamName == "source" ? 6 : -104; }}"""
        methods[kind + "Switch"] = f"""AppContext.SetSwitch("System.Linq.Enumerable.IsSizeOptimized", true);
        IEnumerable<int> q = new List<int> {{ x, ~x }};
        return {call};"""
        for mode, suffix in enumerate(MODES):
            methods[kind + "Cursor" + suffix] = f"""var q = new Cursor(x, {mode});
        int result;
        try {{ result = {call}; }}
        catch (InvalidOperationException e) {{ result = e.Message.Length; }}
        catch (FormatException) {{ result = -21; }}
        catch (ArgumentException) {{ result = -22; }}
        return unchecked(result + 100 * q.Opens + 1000 * q.Moves + 10000 * q.Reads + 100000 * q.Closes);"""
    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    return "using System.Collections;\nusing System.Collections.Generic;\n" + text + CURSOR, names


def prepare(out):
    return compile_cases(out, source, "FirstValues")


def terminal_frames(dispatch, managed, dll):
    require(not any(r[2] == "1002F" and r[3] in ("00000001", "00000007") for r in dispatch),
            "legacy First dispatch")
    frames = [f for f in parse_events(managed) if isinstance(f, LinkedFrame) and f.row[5] == LINQ]
    members = {f.row[4]: f.row[6] for f in frames}
    require(len(members) == 3 and set(members.values()) == set(ROOTS.values()) and
            all(f.row[1] == dll and f.row[4].startswith("2B") and members[f.row[4]] == f.row[6] for f in frames),
            "First MethodSpec identity")
    calls = [(r[4], r[5], r[1], r[3]) for r in dispatch if r[2] == "28" and r[3] in members]
    require(calls == [(f.row[0], f.row[2], f.row[3], f.row[4]) for f in frames], "First entry")
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in dispatch if r[0].startswith("System.Linq.Enumerable::First")
             and r[2] in ("20000", "20001")]
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in frames], "First exit")
    return frames


SERVICES = {
    "GetEnumerator": ("IL_001F", "0A000043", "0600A411"),
    "MoveNext": ("IL_0026", "0A000026", "0600A147"),
    "get_Current": ("IL_0031", "0A000044", "0600A412"),
    "Dispose": ("IL_003F", "0A000027", "060015A4"),
}


def check_cursor(body, mode, dll):
    steps = ["GetEnumerator", "MoveNext"]
    if mode not in ("Empty", "Move"):
        steps.append("get_Current")
    steps.append("Dispose")
    faults = {"Move": ("MoveNext",), "Read": ("get_Current",), "Close": ("Dispose",),
              "Replace": ("get_Current", "Dispose")}
    name = body.row[0]
    require(len(body.children) == 3 * len(steps), name + " short circuit")
    for i, step in enumerate(steps):
        site, operand, method = SERVICES[step]
        service, start, close = body.children[3 * i:3 * i + 3]
        outcome = "callback-unwind" if step in faults.get(mode, ()) else "callback-return"
        require(all(isinstance(e, LinkedEvent) for e in (service, start, close)) and
                service.event == "service" and service.row[3:7] == (site, operand, CORE, method) and
                start.event == "callback" and start.row[1:5] == service.row[1:5] and
                start.row[5] == dll and start.row[7] == "Cursor::" + step and
                close.row == start.row and close.event == outcome, name + " " + step)
    return len(steps)


def check_index(body, array, empty):
    name = body.row[0]
    count, item = ("06000311", "06000312") if array else ("0600A445", "0600A44B")
    require(len(body.children) == 1 + int(not empty), name + " unexpected indexed work")
    accessors = [child(body, 0, "IL_000B", "0A000048", CORE, count)]
    if not empty:
        accessors.append(child(body, 1, "IL_0018", "0A00009C", CORE, item))
    for prop in accessors:
        require(len(prop.children) == int(array), name + " unexpected accessor work")
        if array:
            cast = prop.children[0]
            require(isinstance(cast, LinkedEvent) and cast.event == "service" and
                    cast.row[3:7] == ("IL_0001", "2B00008F", CORE, "06008361"), name + " array cast")


def validate(data, dispatch, managed, dll):
    frames = terminal_frames(dispatch, managed, dll)
    pending = iter(frames)
    counts = items = misses = nulls = callbacks = disposals = switches = 0
    for name in data:
        kind = next(k for k in ROOTS if name.startswith(k))
        case = name[len(kind):]
        missing = case.endswith("Empty") and kind == "First"
        fault = case.startswith("Cursor") and case[6:] not in ("Empty", "Hit")
        null = case == "Null"
        for _ in INPUTS:
            frame = next(pending)
            require(frame.row[0] == "SumCases::" + name and frame.row[6] == ROOTS[kind] and
                    frame.outcome == ("unwind" if null or fault or missing else "return") and
                    len(frame.children) == 1 + missing, name + " wrapper")
            helper = child(frame, 0, "IL_0003", "2B000045", LINQ, "0600006F", null or fault)
            if null:
                require(len(helper.children) == 1, name + " null guard")
                child(helper, 0, "IL_0005", "06000555", LINQ, "06000555", True)
                nulls += 1
                continue
            require(len(helper.children) == 2, name + " lookup")
            flag = child(helper, 0, "IL_000A", "0600005D", LINQ, "0600005D")
            require(len(flag.children) == int(switches == 0), name + " switch initialization count")
            if not switches:
                init = child(flag, 0, "IL_0000", "0400000B", LINQ, "0600014E")
                require(len(init.children) == 1 and isinstance(init.children[0], LinkedEvent) and
                        init.children[0].event == "service" and
                        init.children[0].row[3:7] == ("IL_0007", "0A000001", CORE, "06000C0E"), name + " switch")
            switches += 1
            body = child(helper, 1, "IL_001D", "2B000047", LINQ, "06000070", fault)
            if case.startswith("Cursor"):
                callbacks += check_cursor(body, case[6:], dll)
                disposals += 1
            else:
                check_index(body, case.startswith("Array"), case.endswith("Empty"))
                counts += 1
                items += not case.endswith("Empty")
            if missing:
                check_error(frame.children[-1], False, name)
                misses += 1
    require(next(pending, None) is None, "extra First call")
    return dict(entries=len(frames), counts=counts, items=items, empty_errors=misses,
                null_errors=nulls, callbacks=callbacks, disposals=disposals, switch_reads=switches)


def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    images = dependencies(fx)
    result, paths = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    stats = validate(data, *map(read_rows, paths), digest(dll))
    # Start a fresh context with the switch set before the first linked
    # access. The full run also checks that later writes do not reinitialize it.
    switched = {kind + suffix: data[kind + suffix] for kind in ROOTS for suffix in ("Switch", "ArrayEmpty")}
    result, paths = hosts_run(out / "optimized", hosts, dll, images, switched)
    verify_host(result, switched)
    validate(switched, *map(read_rows, paths), digest(dll))
    sample = {kind + "Array": data[kind + "Array"] for kind in ROOTS}
    # Prebinding unrelated list overrides must not impose either facade on arrays.
    for missing in ({"System.Collections.dll"}, {"System.Collections.dll", "System.Runtime.InteropServices.dll"}):
        partial = [image for image in images if image.name not in missing]
        result, paths = hosts_run(out / f"no-list-{len(missing)}", hosts, dll, partial, sample)
        verify_host(result, sample)
        validate(sample, *map(read_rows, paths), digest(dll))
    no_core = [image for image in images if image.name != "System.Private.CoreLib.dll"]
    rejected, paths = hosts_run(out / "no-core", hosts, dll, no_core, sample)
    verify_host(rejected, sample, sample, 5)
    require(not any(map(read_rows, paths)), "execution without CoreLib")
    no_linq = [image for image in images if image.name != "System.Linq.dll"]
    legacy, paths = hosts_run(out / "no-linq", hosts, dll, no_linq, sample)
    verify_host(legacy, sample)
    require(not read_rows(paths[1]) and sum(r[2] == "1002F" for r in read_rows(paths[0])) ==
            len(sample) * len(INPUTS), "missing unregistered LINQ control")
    print("PASS First values", len(data) * len(INPUTS), stats)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
