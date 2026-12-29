"""Run with --hosts DIR --runtime FX --out NEW and optional --baseline OLD.

Requires SDK 10.0.403 and Windows x64 .NET 10.0.14. C# supplies the oracle.
Both priority hosts must produce the same result and the audited host must
show the exact list, wrapper, collection and exception edges. Exit 0 on PASS.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add import COLLECTIONS
from list_add_linked import reference
from list_range_linked import APPEND, INSERT, TARGETS, native
from migration import require

LINQ = "1c6886fb239a6af59da0dc1561d9f010e2e983a1e826d6e8f8a61f7ea42a3af1"
IMPL = {**IMAGES, "System.Collections.dll": COLLECTIONS, "System.Linq.dll": LINQ}
# Per invocation. Empty sources consume Count only. An empty generator
# produces an array, whereas an empty partition retains its query handle.
ROUTES = {
    "AppendRange": [(APPEND, "query")],
    "InsertRange": [(INSERT, "query")],
    "AppendRepeat": [(APPEND, "query")],
    "InsertRepeat": [(INSERT, "query")],
    "Partition": [(APPEND, "query"), (INSERT, "query")],
    "LiveList": [(APPEND, "list"), (INSERT, "list")],
    "LiveArray": [(INSERT, "array"), (APPEND, "array")],
    "AliasGrow": [(INSERT, "list")],
    "AliasSpare": [(INSERT, "list")],
    "AliasAppend": [(APPEND, "list")],
    "Empty": [(APPEND, "direct"), (INSERT, "direct"), (APPEND, "list"), (INSERT, "array"), (APPEND, "query")],
    "Guards": [(INSERT, "index"), (INSERT, "index"), (INSERT, "null"), (APPEND, "query")],
    "Overflow": [(APPEND, "overflow")],
    "OverflowInsert": [(INSERT, "overflow")],
    "EscapedOverflow": [(INSERT, "overflow")],
    "Escapes": [(INSERT, "index")],
    "Recovery": [(APPEND, "query"), (INSERT, "array")],
}
FAULTS = {
    "index": ("06002453", "IL_0008"),
    "null": ("06002473", "IL_000B"),
    "overflow": ("0600A462", "IL_0007"),
}
SITES = {APPEND: ("IL_0015", "IL_004C"), INSERT: ("IL_0026", "IL_00B6")}
MEMBERS = ("0A0014AE", "0A001EBC")
VIEW = ("0600A1A6", "0600A1A9")
BACKING = {"list": ("0600A445", "0600A45F"), "array": ("06000311", "06000310")}
INTERFACE = ("0600A3F9", "0600A3FE")
ESCAPES = ("EscapedOverflow", "Escapes")
LEGACY = ("AppendRange", "InsertRange", "AppendRepeat", "InsertRepeat", "Partition",
          "LiveList", "LiveArray", "Empty", "Recovery")


def path(frame, app, name, method, group):
    require(frame.row[0] == "Entry::" + name and frame.row[1] == app and frame.row[4].startswith("0A") and
            frame.row[5:] == (CORE, TARGETS[method], method), name + " wrong list entry")
    require(frame.outcome == ("unwind" if group in FAULTS else "return"), name + " wrong outcome")
    events = list(frame.events())[1:-1]
    require(all(e.row[1] == e.row[5] == CORE for e in events), name + " wrong dependency")
    throws = [e.row[2:4] for e in events if e.event == "throw"]
    fault = ("0600A453", "IL_0039") if group == "overflow" and method == APPEND else FAULTS.get(group)
    require(throws == ([fault] if fault else []), name + " wrong throw site")
    count = 0 if group in ("index", "null") else 1 if name == "Empty" or group == "overflow" else 2
    calls = [e for e in events if e.row[4] in MEMBERS and e.event in ("enter", "service")]
    expected = []
    for i in range(count):
        query = group in ("query", "overflow")
        target = INTERFACE[i] if query else BACKING["array"][i] if group == "direct" else VIEW[i]
        expected.append(("service" if query else "enter", TARGETS[method], SITES[method][i], MEMBERS[i], target))
        if group in BACKING:
            expected.append(("enter", VIEW[i], ("IL_0006", "IL_0008")[i], MEMBERS[i], BACKING[group][i]))
    require([(e.event, *e.row[2:5], e.row[6]) for e in calls] == expected, name + " wrong collection path")
    require(not any(e.event.startswith("callback") or e.row[6] in ("0600A411", "0600A147") for e in events),
            name + " used enumerator instead of collection dispatch")


def check(hosts, fx, out, caller, label, oracle):
    values, trace, frames = capture(hosts, fx, out, caller, label, tuple(ROUTES), oracle)
    require(not native(trace), label + " reached native list range")
    for name in ROUTES:
        for x, expected in zip(INPUTS, oracle[name], strict=True):
            if name in ESCAPES:
                require(expected == 0 and values[name, x] == (-2147483648, 6), name + " lost exception or sentinel")
            else:
                require(values[name, x] == (expected, 0), name + " mismatch")
    log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
    for name, reason, origin in (("EscapedOverflow", "OverflowException", FAULTS["overflow"]),
                                 ("Escapes", "ArgumentOutOfRangeException", FAULTS["index"])):
        text = f"System.{reason} [ListRangeViews.dll!Entry.{name}] origin=0x{origin[0]} {origin[1]}"
        require(log.count(text) == len(INPUTS), name + " wrong origin")
    roots = [f for f in frames if f.row[7] in TARGETS]
    routes = [(name, *route) for name, steps in ROUTES.items() for route in steps * len(INPUTS)]
    app = digest(caller)
    for frame, route in zip(roots, routes, strict=True):
        path(frame, app, *route)
    dispatch = [(r[3], r[2]) for r in trace if r[0] in TARGETS and r[2] in ("20000", "20001")]
    require(dispatch == [(f.row[6], "20000" if f.outcome == "return" else "20001") for f in roots],
            label + " incomplete root dispatch")
    print(label, "PASS", len(roots), "managed range calls,", len(INPUTS) * len(ESCAPES), "expected exceptions")


def verify(hosts, runtime, out, baseline=None):
    out.mkdir(parents=True)
    require(subprocess.check_output(["dotnet", "--version"], cwd=out, text=True, timeout=60).strip() == "10.0.403",
            "wrong SDK")
    fx = [runtime / name for name in IMPL]
    require(all(digest(file) == IMPL[file.name] for file in fx), "wrong framework")
    source = Path(__file__).with_name("ListRangeViews.cs").read_text(encoding="utf-8")
    caller, oracle = reference(out, "ListRangeViews", source, tuple(ROUTES))
    if baseline:
        old, _, _ = capture(baseline, fx[:-1], out, caller, "before", tuple(ROUTES), oracle)
        log = (out / "before.priority_plain.log").read_text(encoding="utf-8")
        require(all(v == (-2147483648, 5) for v in old.values()) and
                log.count("unsupported insertion collection") == len(old), "wrong baseline")
    for label, order in (("forward", fx[:-1]), ("reverse", fx[-2::-1]), ("with-linq", fx), ("reverse-linq", fx[::-1])):
        check(hosts, order, out, caller, label, oracle)
    # The original list registration remains independent of these linked
    # calls. Without the facade it still handles these control inputs.
    values, trace, frames = capture(hosts, fx[:2], out, caller, "without-collections", LEGACY, oracle)
    require(not any(f.row[7] in TARGETS for f in frames) and
            len(native(trace)) == len(INPUTS) * sum(len(ROUTES[name]) for name in LEGACY) and
            all(values[name, x] == (v, 0) for name in LEGACY for x, v in zip(INPUTS, oracle[name], strict=True)),
            "wrong missing facade behavior")
    print("PASS retained native controls", len(values), "rows")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out", "baseline"):
        parser.add_argument("--" + option, type=Path, required=option != "baseline")
    verify(**{k: p.resolve() if p else None for k, p in vars(parser.parse_args()).items()})
