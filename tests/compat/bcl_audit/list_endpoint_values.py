"""Verify Int32 Last and Single overloads without a predicate on lists and arrays."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))

from linked_events import LinkedEvent, LinkedFrame
from list_endpoints import terminal_frames
from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


ROOTS = {"Last": "06000089", "LastDefault": "0600008B", "LastValue": "0600008C",
         "Single": "060000FE", "SingleDefault": "06000100", "SingleValue": "06000101"}


def source():
    methods = {}
    for kind in ROOTS:
        terminal = "Last" if kind.startswith("Last") else "Single"
        member = terminal if kind == terminal else terminal + "OrDefault"
        call = f"q.{member}({'x' if kind.endswith('Value') else ''})"
        for count, case in enumerate(("Empty", "One", "Two")):
            error = (count == 0 and kind == terminal) or (count == 2 and terminal == "Single")
            body = f"""try {{ {call}; return -101; }}
        catch (InvalidOperationException e) {{ return e.Message.Length; }}""" if error else f"return {call};"
            values = ("x", "~x")[:count]
            vector = f"var q = new int[{count}];" + "".join(f" q[{i}] = {v};" for i, v in enumerate(values))
            methods[kind + "Array" + case] = f"{vector}\n        {body}"
            create = "var a = new List<int>();" + "".join(f" a.Add({v});" for v in values)
            views = (("List", "List<int>"), ("Interface", "IList<int>"), ("ReadOnly", "IReadOnlyList<int>"))
            for view, contract in views:
                probe = " if (q[0] != x) return -102;" if count and view != "List" else ""
                methods[kind + view + case] = f"""{create}
        {contract} q = a;{probe}
        {body}"""
        methods[kind + "Null"] = f"""IList<int> q = null;
        try {{ {call}; return -103; }}
        catch (ArgumentNullException e) {{ return e.ParamName == "source" ? 6 : -104; }}"""
    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    return "using System.Collections.Generic;\n" + text, names


def prepare(out):
    return compile_cases(out, source, "ListValues")


def check_error(error, multiple, name):
    token, getter, site = (("06000557", "06000006", "IL_0081") if multiple else
                           ("06000559", "06000008", "IL_000B"))
    require(isinstance(error, LinkedFrame) and error.outcome == "unwind" and
            error.row[3:7] == (site, token, LINQ, token), name + " throw helper")
    path = [(e.event, *e.row[5:7]) for e in error.events()]
    for edge in (("enter", LINQ, getter), ("enter", LINQ, "06000003"), ("enter", LINQ, "06000002"),
                 ("enter", LINQ, "06000004"), ("service", CORE, "06002C7D"),
                 ("service", CORE, "060018C5"), ("throw", LINQ, token)):
        require(path.count(edge) == 1, name + " exception message or constructor")


def check_reads(body, name, last, array, read, multiple):
    size, item = ("06000311", "06000312") if array else ("0600A445", "0600A44B")
    expected = [("IL_000B" if last else "IL_0015", "0A000048", CORE, size)]
    if read:
        expected.append(("IL_001C" if last else "IL_0036", "0A00009C", CORE, item))
    require(len(body.children) == len(expected) + multiple, name + " unexpected enumeration")
    for i, target in enumerate(expected):
        prop = body.children[i]
        require(isinstance(prop, LinkedFrame) and prop.row[3:7] == target and prop.outcome == "return",
                name + " incorrect property")
        if array:
            require(len(prop.children) == 1 and isinstance(prop.children[0], LinkedEvent) and
                    prop.children[0].event == "service" and
                    prop.children[0].row[3:7] == ("IL_0001", "2B00008F", CORE, "06008361"),
                    name + " array cast")
        else:
            require(not prop.children, name + " unexpected list service")
    if multiple:
        check_error(body.children[-1], True, name)


def validate(data, dispatch, managed, dll):
    frames = terminal_frames(dispatch, managed, ROOTS)
    pending = iter(frames)
    counts = items = empty = duplicates = nulls = 0
    for name in data:
        kind = max((k for k in ROOTS if name.startswith(k)), key=len)
        case = name[len(kind):]
        last = kind.startswith("Last")
        missing = case.endswith("Empty") and kind in ("Last", "Single")
        null = case == "Null"
        multiple = not last and case.endswith("Two")
        read = not case.endswith("Empty") and not multiple
        for _ in INPUTS:
            frame = next(pending)
            require(frame.row[:2] == ("SumCases::" + name, dll) and frame.row[4].startswith("2B") and
                    frame.row[6] == ROOTS[kind] and len(frame.children) == 1 + missing and
                    frame.outcome == ("unwind" if null or missing or multiple else "return"), name + " wrapper")
            helper = frame.children[0]
            target = ("2B00005B", LINQ, "0600008F") if last else ("2B0000C6", LINQ, "06000104")
            require(isinstance(helper, LinkedFrame) and helper.row[3:7] == ("IL_0003", *target) and
                    helper.outcome == ("unwind" if null or multiple else "return"), name + " lookup")
            if null:
                first = helper.children[0]
                require(len(helper.children) == 1 and isinstance(first, LinkedFrame) and
                        first.outcome == "unwind" and first.row[3:7] == ("IL_0005", "06000555", LINQ, "06000555"),
                        name + " null source")
                nulls += 1
                continue
            if last:
                nested = helper.children[0]
                require(len(helper.children) == 1 and isinstance(nested, LinkedFrame) and
                        nested.row[3:7] == ("IL_0016", "2B00005D", LINQ, "06000090") and
                        nested.outcome == "return", name + " forwarded lookup")
                helper = nested
            check_reads(helper, name, last, case.startswith("Array"), read, multiple)
            if missing:
                check_error(frame.children[-1], False, name)
            counts += 1
            items += read
            empty += missing
            duplicates += multiple
    require(next(pending, None) is None, "extra lookup")
    return dict(entries=len(frames), counts=counts, items=items, empty_errors=empty,
                multiple_errors=duplicates, null_errors=nulls)


def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    images = dependencies(fx)
    result, paths = hosts_run(out / "loaded", hosts, dll, images, data)
    verify_host(result, data)
    stats = validate(data, *map(read_rows, paths), digest(dll))
    sample = {k + "ArrayOne": data[k + "ArrayOne"] for k in ROOTS}
    no_core = [image for image in images if image.name != "System.Private.CoreLib.dll"]
    rejected, paths = hosts_run(out / "no-core", hosts, dll, no_core, sample)
    verify_host(rejected, sample, sample, 5)
    require(not any(map(read_rows, paths)), "execution without CoreLib")
    no_linq = [image for image in images if image.name != "System.Linq.dll"]
    legacy, paths = hosts_run(out / "no-linq", hosts, dll, no_linq, sample)
    verify_host(legacy, sample)
    require(not read_rows(paths[1]) and sum(r[2] == "1002F" for r in read_rows(paths[0])) ==
            len(sample) * len(INPUTS), "missing legacy path")
    print("PASS List values", len(data) * len(INPUTS), stats)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("runtime", "hosts", "out"):
        parser.add_argument("--" + argument, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
