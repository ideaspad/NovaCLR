"""Int32 generator indexers keep modular Range fields and exact exception timing."""
import argparse
from pathlib import Path

from element_at_index import accessors, check_linq_error, child, terminal_frames
from migration import require
from single_predicate import prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


def source():
    methods = {}
    cases = {"Raw": "x", "Head": "Index.FromStart(1)", "Tail": "^1", "Past": "^0", "Large": "^int.MaxValue"}
    for kind, create in (("Range", "Range(int.MaxValue - 2, 3)"), ("Repeat", "Repeat(x, 3)")):
        for key, member in (("At", "ElementAt"), ("Default", "ElementAtOrDefault")):
            for case, index in cases.items():
                methods[key + kind + case] = f"""var q = Enumerable.{create};
        try {{ return q.{member}({index}); }}
        catch (ArgumentOutOfRangeException e) {{
            return e.ParamName == "index" ? 500 + e.Message.Length : -190;
        }}"""
    methods["LargeRange"] = "return Enumerable.Range(1, int.MaxValue).ElementAt(^1);"
    methods["LargeRepeat"] = "return Enumerable.Repeat(x, int.MaxValue).ElementAtOrDefault(^int.MaxValue);"
    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    return text, names


def prepare(out):
    return compile_cases(out, source, "ElementAtPartition")

LIMIT = ("LargeRange", "LargeRepeat")


def check_range(count):
    require(len(count.children) == 2, "range size")
    child(count, 0, "IL_000C", "0A0002D8", CORE, "060016D9")
    child(count, 1, "IL_0017", "2B000130", CORE, "060016B2")


def validate(data, dispatch, managed, dll):
    excluded = {"SumCases::" + k for k in LIMIT}
    for name, site, token in (("LargeRange", "IL_0012", "2B000002"), ("LargeRepeat", "IL_0016", "2B000004")):
        calls = [r[1:4] for r in dispatch if r[4] == "SumCases::" + name and r[1] == site]
        require(calls == [(site, "28", token)] * len(INPUTS), name + " limit before managed dispatch")
    require(all(r[3] in ("0000002A", "0000002B") for r in dispatch if r[2] == "1002F"), "unexpected native query")
    frames = terminal_frames([r for r in dispatch if r[4] not in excluded], managed, dll)
    pending = iter(frames)
    counts = items = errors = 0
    for name in data:
        if name in LIMIT:
            require(not any(r[0] == "SumCases::" + name for r in managed), name + " entered despite limit")
            continue
        default = name.startswith("Default")
        repeat = "Repeat" in name
        case = name.split("Repeat" if repeat else "Range", 1)[1]
        index = case != "Raw"
        tail = index and case != "Head"
        size, item = ("06000277", "06000280") if repeat else ("06000260", "06000268")
        for x in INPUTS:
            frame = next(pending)
            require(frame.row[0] == "SumCases::" + name, name + " partition order")
            missing = case in ("Past", "Large") if index else not 0 <= x < 3
            probes, read = accessors(frame, default, index, tail, missing, LINQ, size, item)
            for count in probes:
                if repeat:
                    require(not count.children, name + " repeat count")
                else:
                    check_range(count)
            counts += len(probes)
            if not read:
                continue
            items += 1
            if not repeat:
                check_range(child(read, 0, "IL_0002", "0A0002DE", LINQ, size))
                counts += 1
            if missing:
                require(len(read.children) == 2 - repeat, name + " bounds timing")
                check_linq_error(child(read, 1 - repeat, "IL_000A", "06000556", LINQ, "06000556", True))
                errors += 1
            elif repeat:
                require(not read.children, name + " repeated value")
            else:
                require(len(read.children) == 3, name + " range value")
                child(read, 1, "IL_0016", "2B000133", CORE, "060016B2")
                child(read, 2, "IL_0021", "0A0002E1", CORE, "0600167E")
    require(next(pending, None) is None, "extra partition lookup")
    return dict(entries=len(frames), counts=counts, items=items, bounds=errors)


def check(out, fx, hosts):
    dll, names = prepare(out)
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    data = {k: v for k, v in reference.items() if k not in PROBES}
    result, paths = hosts_run(out / "loaded", hosts, dll, dependencies(fx), data)
    verify_host(result, data, LIMIT, 7, "generated sequence limit")
    print("PASS partitions", validate(data, *map(read_rows, paths), digest(dll)),
          "limit rejections", len(LIMIT) * len(INPUTS))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("runtime", "hosts", "out"):
        parser.add_argument("--" + argument, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
