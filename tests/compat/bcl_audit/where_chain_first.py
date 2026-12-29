"""Exercise ordered multicast predicates in chained Where queries ending in First."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))

from first_where import check_callbacks, terminal_frames
from first_select import check_calls
from element_at_index import child
from linked_events import LinkedEvent, LinkedFrame, parse_events
from list_endpoint_values import check_error
from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


SWITCH = 'AppContext.SetSwitch("System.Linq.Enumerable.IsSizeOptimized", true);'


def source(small):
    methods = {}
    cases = {"First": ("Hit", "Miss", "HeadRetry", "Empty"),
             "Default": ("TailRetry", "Empty", "Twice"),
             "Explicit": ("Miss", "ThirdRetry", "Deep")}
    for kind, scenarios in cases.items():
        call = {"First": "q.First()", "Default": "q.FirstOrDefault()", "Explicit": "q.FirstOrDefault(~x)"}[kind]
        for shape, item in (("Array", "int[]"), ("List", "List<int>")):
            for order in ("AB", "BA"):
                for case in scenarios:
                    name = kind + shape + order + case
                    source_values = "" if case == "Empty" else "1, 2, 3, 4"
                    sequence = f"a.Where({order[0]}).Where({order[1]})"
                    if case in ("Deep", "ThirdRetry"):
                        sequence += ".Where(C)"
                    lines = [SWITCH] if small else []
                    lines += [f"var a = new {item} {{ {source_values} }};", "int trace = 0, faults = 0;"]
                    fault = {"HeadRetry": order[0] + "1", "TailRetry": order[1] + "2",
                             "ThirdRetry": "C"}.get(case)
                    # Both multicast listeners run. Only the last return value
                    # decides whether the next Where is entered.
                    for index, label in enumerate(("A1", "A2", "B1", "B2", "C"), 1):
                        if label == "C" and not sequence.endswith("(C)"):
                            break
                        target = label[0] + " +=" if label.endswith("2") else f"Func<int, bool> {label[0]} ="
                        fail = "if (++faults == 1) throw new FormatException(); " if label == fault else ""
                        value = {"A1": "n == 1", "A2": "n != 1", "B1": "n == 2",
                                 "B2": "false" if case == "Miss" else "n != 2", "C": "n != 3"}[label]
                        gc = "GC.Collect(); " if label == "A2" and case in ("Hit", "ThirdRetry") else ""
                        lines.append(f"{target} n => {{ trace = unchecked(trace * 31 + n * 10 + {index}); "
                                     f"{fail}{gc}return {value}; }};")
                    lines += [f"var q = {sequence};", "if (trace != 0) return -81;"]
                    if fault:
                        lines += [f"try {{ {call}; return -82; }}", "catch (FormatException) { GC.Collect(); }"]
                    if kind == "First" and case in ("Miss", "Empty"):
                        lines += ["int result;", f"try {{ {call}; return -83; }}",
                                  "catch (InvalidOperationException e) { result = e.Message.Length; }"]
                    else:
                        lines += [f"int result = {call};"]
                    if case == "Twice":
                        lines += ["a[0] = 7;", f"result = unchecked(result * 17 + {call});"]
                    lines += ["return unchecked(x + trace * 31 + faults * 100 + result);"]
                    methods[name] = "\n        ".join(lines)
    code, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    if small:
        # Main's Row helper uses LINQ before invoking the first fixture.
        marker = "        Console.Error.WriteLine"
        code = code.replace(marker, "        " + SWITCH + "\n" + marker)
    return "using System.Collections.Generic;\n" + code, names


def prepare(out, small):
    return compile_cases(out, lambda: source(small), "WhereChain" + ("Small" if small else ""))


def layers(name):
    return ["06000145"] * (3 if name.endswith(("Deep", "ThirdRetry")) else 2)


def check_sources(data, managed, small):
    where = iter(f for f in parse_events(managed) if isinstance(f, LinkedFrame) and
                 f.row[5:7] == (LINQ, "06000145"))
    overrides = 0
    for name in data:
        empty = not small and "Array" in name and name.endswith("Empty")
        if small:
            start, initial, virtual, operand, ctor = "0039", "0A000194", "060003BA", "0A0003AA", "060003B7"
        elif "List" in name:
            start, initial, virtual, operand, ctor = "0067", "0A000196", "06000386", "0A000390", "06000382"
        else:
            start, initial, virtual, operand, ctor = "0055", "0A000195", "06000377", "0A000389", "06000373"
        for _ in INPUTS:
            for i in range(len(layers(name))):
                body = next(where)
                require(body.row[0] == "SumCases::" + name and body.outcome == "return" and
                        not any(e.event.startswith("callback") for e in body.events()), name + " eager Where")
                if not i or empty:
                    make = ("IL_004D", "2B000035", CORE, "060002BC") if empty else ("IL_" + start, initial, LINQ, ctor)
                    check_calls(body, [("IL_0026", "0600005D", LINQ, "0600005D"), make])
                    continue
                impl, = check_calls(body, [("IL_0020", "0A000193", LINQ, virtual)])
                combine, _ = check_calls(impl, [("IL_000D", "2B000142", LINQ, "06000560"),
                                                ("IL_0012", operand, LINQ, ctor)])
                check_calls(combine, [("IL_0000", "0A00065E", LINQ, "06000562")])
                overrides += 1
    require(next(where, None) is None, "unexpected Where")
    return overrides


def listener_groups(name, attempt):
    # Each tuple is the order of application listeners for one source item.
    # A rejects 1, B rejects 2, and the optional third predicate rejects 3.
    ab = "AB" in name
    first, second = ((0, 1), (2, 3)) if ab else ((2, 3), (0, 1))
    both = first + second
    if name.endswith("Empty"):
        return []
    if name.endswith("Twice") and attempt:
        return [both]
    if name.endswith("Miss"):
        return [first, both, both, both] if ab else [first] * 4
    if name.endswith("HeadRetry") and not attempt:
        return [first[:1]]
    if name.endswith("TailRetry") and not attempt:
        return [first, both] if ab else [both]
    groups = [first, both] if ab else [both, first]
    if len(layers(name)) == 3:
        times = 1 if name.endswith("ThirdRetry") and not attempt else 2
        return groups + [both + (4,)] * times
    return groups + [both]


def compact_body(helper, attempt, miss, fault, count):
    body = child(helper, 1, "IL_001D", "2B000047", LINQ, "06000070", fault)
    expected = [("IL_001F", "0A000043", LINQ, "060001CD"), ("IL_0026", "0A000026", LINQ, "060003B9")]
    if not (fault or miss):
        expected.append(("IL_0031", "0A000044", LINQ, "060001CA"))
    expected.append(("IL_003F", "0A000027", LINQ, "060001CC"))
    calls = check_calls(body, expected, 1 if fault else None)
    require(calls[-1] is body.children[-1], "missing compact finally")
    check_calls(calls[0], [("IL_0016", "0A000255", LINQ, "060003B8")] * attempt)
    move = calls[1]
    advance = ("IL_0054", "0A000026", CORE, "0600A147")
    each = [advance, ("IL_0031", "0A000025", CORE, "0600A412"), ("IL_003E", "0A00027F", CORE, "06001322")]
    services = [c.row[3:7] for c in move.children if isinstance(c, LinkedEvent) and c.event == "service"]
    require(services == [("IL_0018", "0A000024", CORE, "0600A411")] + each * count + [advance] * miss,
            "compact source traversal")
    return move


def check_groups(body, name, groups, small, miss, fault, dll):
    site = "IL_003E" if small else "IL_0027" if "List" in name else "IL_001C"
    closure = (site, "0A00027F", LINQ, "06000563")
    expected = [closure] * len(groups)
    if small:
        expected += [("IL_005C", "0A0001C4", LINQ, "060001CC")] * miss
    elif "List" in name:
        length = ("IL_003A", "0A000015", CORE, "06001E7A")
        item = ("IL_001A", "0A000016", CORE, "06001E79")
        expected = [("IL_000D", "2B000008", CORE, "06007CAC")] + [length, item, closure] * len(groups) + [length] * miss
    calls = check_calls(body, expected, len(expected) - 1 if fault else None)
    closures = [c for c in calls if c.row[6] == "06000563"]
    for i, (frame, group) in enumerate(zip(closures, groups, strict=True)):
        sites = [("IL_0007" if j < 2 else "IL_0015", listener) for j, listener in enumerate(group)]
        throwing = fault and i == len(groups) - 1
        inner = [("IL_0007", "0A00027F", LINQ, "06000563")] if len(layers(name)) == 3 else []
        check_calls(frame, inner)
        check_callbacks(frame, name, dll, sites, throwing)


def validate(data, dispatch, managed, dll, small):
    require(not any(r[2] == "1002F" and r[3] == "0000002F" for r in dispatch), "legacy Where")
    frames = terminal_frames(data, dispatch, managed, dll, layers)
    overrides = check_sources(data, managed, small)
    pending = iter(frames)
    reads = callbacks = faults = retries = 0
    for name in data:
        miss = name.endswith(("Miss", "Empty"))
        failure = miss and name.startswith("First")
        for _ in INPUTS:
            for attempt in range(2 if name.endswith(("Twice", "Retry")) else 1):
                fault = name.endswith("Retry") and not attempt
                groups = listener_groups(name, attempt)
                frame = next(pending)
                require(frame.outcome == ("unwind" if fault or failure else "return") and
                        len(frame.children) == 1 + failure, name + " First wrapper")
                if failure:
                    check_error(frame.children[-1], False, name)
                helper = child(frame, 0, "IL_0003", "2B000045", LINQ, "0600006F", fault)
                require(len(helper.children) == 2, name + " TryGetFirst")
                child(helper, 0, "IL_000A", "0600005D", LINQ, "0600005D")
                if small:
                    body = compact_body(helper, attempt, miss, fault, len(groups))
                elif "Array" in name and name.endswith("Empty"):
                    body = child(helper, 1, "IL_001D", "2B000047", LINQ, "06000070")
                    check_calls(body, [("IL_000B", "0A000048", CORE, "06000311")])
                    continue
                else:
                    token = "0600038A" if "List" in name else "0600037E"
                    body = child(helper, 1, "IL_0025", "0A00004A", LINQ, token, fault)
                check_groups(body, name, groups, small, miss, fault, dll)
                reads += len(groups)
                callbacks += sum(map(len, groups))
                faults += int(fault)
                retries += attempt
    require(next(pending, None) is None, "extra First")
    return dict(overrides=overrides, terminals=len(frames), reads=reads, callbacks=callbacks,
                faults=faults, repeated=retries)


def check(out, fx, hosts):
    for small in (False, True):
        dest = out / ("small" if small else "default")
        dll, names = prepare(dest, small)
        reference = oracle(dest, "reference", dll, names, fx / "System.Linq.dll")
        data = {k: v for k, v in reference.items() if k not in PROBES}
        result, paths = hosts_run(dest / "loaded", hosts, dll, dependencies(fx), data)
        verify_host(result, data)
        stats = validate(data, *map(read_rows, paths), digest(dll), small)
        print("PASS Where chain", dest.name, len(data) * len(INPUTS), stats)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
