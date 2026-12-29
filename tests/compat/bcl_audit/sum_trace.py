"""Verify the existing native Int32 Sum route in both captured DLLs.

After sum_cases.py and sum_threshold.py (their default parity checks may fail),
run sum_trace.py --base BASE --sweep SWEEP --width 8 --runtime FX --hosts HOSTS
--out NEW. Requires .NET SDK 10.0.403 and FX 10.0.14. Exit 0 proves the exact
native path and software results, including fallback without System.Linq.dll.
Hardware differences are reported independently. Never counts this as managed IL.
"""
import argparse
import csv
from itertools import groupby, zip_longest
import json
import os
from pathlib import Path
import re

from external_cases import build
from migration import EVIDENCE, require
from sum_cases import INPUTS, PROBES, WIDTHS, args, digest, framework, observe, oracle, run, source
from sum_threshold import sweep


# Instrumentation labels describe dispatch, not the outcome of a call.
NATIVE = {
    "Accelerated": ("100B9", "00000018"), "Width": ("100B9", "00000104"),
    "Ctor": ("100B8", "00000001"), "Add": ("100B8", "0000000B"),
    "Set": ("100B8", "0000000A"), "HResult": ("1004A", "00000000"),
    "Sum": ("1002F", "00000006")
}
OVERFLOW = -2146233066


def sites(rows, names):
    # Group by the actual MethodDef from the independently inspected assembly.
    result = {}
    for caller, group in groupby(rows, key=lambda row: row[0]):
        methods = list(group)
        roles = [r[5] for r in methods]
        name = caller.removeprefix("SumCases::")
        expected = [name] if name in PROBES else ["Sum", "HResult"]
        if name.startswith("List"):
            expected = ["Ctor", "Add"] + ["Set"] * roles.count("Set") + expected
        require(roles == expected and len({r[1] for r in methods}) == 1 and caller not in result,
                "unexpected IL for " + caller)
        result[caller] = methods
    require(list(result) == ["SumCases::" + name for name in names], "missing or reordered caller")
    return result


def expected_dispatch(methods, reference, *, accelerated=False):
    handlers = NATIVE
    if accelerated:
        # The x64 AVX2 build advertises a separate capability service and
        # eight Int32 lanes even when System.Linq is not installed.
        handlers = {**NATIVE, "Accelerated": ("100B9", "00000031"), "Width": ("100B9", "00000108")}
    for caller, calls in methods.items():
        name = caller.removeprefix("SumCases::")
        # In these generated probes the only loop calls List.Add once per element.
        length = int(re.search(r"\d+$", name)[0]) if name.startswith("List") else 0
        for index, value in enumerate(reference[name]):
            for _, method, pc, op, token, role in calls:
                if role == "HResult" and value != OVERFLOW:
                    continue
                for _ in range(length if role == "Add" else 1):
                    yield INPUTS[index], (caller, pc, op, token, caller, method)
                    yield INPUTS[index], (caller, pc, *handlers[role], caller, method)


def traces(methods, reference, dispatch, managed, *, accelerated=False):
    require(not managed, "unexpected managed evidence on a native-only route")
    expected = expected_dispatch(methods, reference, accelerated=accelerated)
    count = 0
    for i, (want, row) in enumerate(zip_longest(expected, dispatch), 1):
        require(want is not None, f"extra dispatch row {i}")
        x, fields = want
        if row is None or tuple(row) != fields:
            raise ValueError(f"dispatch row {i} input={x} expected {fields} got {row}")
        count += fields[2:4] == NATIVE["Sum"]
    require(count == (len(methods) - len(PROBES)) * len(INPUTS), "Sum count")
    return count


def checked_images(runtime):
    with (EVIDENCE / "loads.csv").open(encoding="utf8") as stream:
        locked = {r["file"]: r["sha256"] for r in csv.DictReader(stream)}
    images = [*framework(runtime), *(runtime / (n + ".dll") for n in (
        "System.Linq", "System.Collections", "System.Memory", "System.Numerics.Vectors",
        "System.Runtime.Intrinsics", "System.Runtime.InteropServices"))]
    require(all(digest(p) == locked[p.name] for p in images), "implementation package drift")
    return images


def capture(out, label, plain, audit, images, dll, table):
    command = [*args(images), dll, table]
    dispatch = out / (label + ".dispatch.tsv")
    managed = out / (label + ".managed.tsv")
    a = run(out, label + ".plain", [plain, *command])
    b = run(out, label + ".audit", [audit, *command, dispatch, managed])
    require((a.returncode, a.stdout, a.stderr) == (b.returncode, b.stdout, b.stderr), label + " hosts")
    return a


def check_trace(folder, label, methods, software, *, accelerated=False):
    managed = (folder / (label + ".managed.tsv")).read_bytes()
    with (folder / (label + ".dispatch.tsv")).open(encoding="ascii", newline="") as stream:
        return traces(methods, software, csv.reader(stream, delimiter="\t", quoting=csv.QUOTE_NONE),
                      managed, accelerated=accelerated)


def verify_case(out, captured, code, names, reader, width, images, plain, audit):
    out.mkdir()
    dll = captured / "caller/bin/Release/net10.0/SumProbe.dll"
    inputs = [plain, audit, dll, *images]
    hashes = {p.name: digest(p) for p in inputs}
    summary = json.loads((captured / "summary.json").read_text(encoding="utf8"))
    require(hashes == summary["sha256"], "captured input drift")
    require((captured / "caller/SumProbe.cs").read_text(encoding="utf8") == code, "wrong source")
    linq = next(p for p in images if p.name == "System.Linq.dll")
    p = run(out, "sites", ["dotnet", "exec", "--fx-version", "10.0.14", reader, dll])
    require(p.returncode == 0 and Path(p.stderr.decode("utf8").strip()).samefile(linq), "IL reader")
    methods = sites([s.split("\t") for s in p.stdout.decode("ascii").splitlines()], names)
    refs = {mode: oracle(out, mode, dll, names, linq) for mode in ("default", "portable")}
    require(refs["default"]["Accelerated"][0] == 1 and refs["default"]["Width"][0] == width,
            "default hardware width")
    sw = refs["portable"]
    totals = {}
    for mode, data in refs.items():
        table = captured / (mode + ".tsv")
        require(table.read_text(encoding="ascii") == "".join(
            "SumCases\t" + n + "\t" + "\t".join(map(str, data[n])) + "\n" for n in names), mode + " expected")
        totals[mode] = check_trace(captured, mode, methods, sw)
        label = mode + ".missing"
        remaining = [p for p in images if p != linq]
        trial = capture(out, label, plain, audit, remaining, dll, table)
        require(observe(trial, data) == sw, label + " results")
        totals[label] = check_trace(out, label, methods, sw)
        # Restore all images in fresh processes and verify real exit codes in both modes.
        replay = capture(out, mode, plain, audit, images, dll, table)
        require(observe(replay, data) == sw, mode + " replay results")
        for suffix in ("plain.out", "plain.err", "audit.out", "audit.err",
                       "dispatch.tsv", "managed.tsv"):
            file = mode + "." + suffix
            require((out / file).read_bytes() == (captured / file).read_bytes(), file + " drift")
    require(hashes == {p.name: digest(p) for p in inputs}, "input changed during replay")
    differences = sum(a != b for n in names if n not in PROBES
                      for a, b in zip(refs["default"][n], sw[n]))
    require(summary["routes"] == {"native": totals["default"], "managed": 0} and
            summary["sum_rows"] == totals["default"], "captured route totals")
    return dict(native=totals, managed=0, default_differences=differences, sha256=hashes)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "base", "sweep", "out"):
        parser.add_argument("--" + arg, required=True, type=Path)
    parser.add_argument("--width", type=int, choices=WIDTHS, required=True)
    opts = parser.parse_args()
    require(not any(k.upper() in ("DOTNET_ENABLEHWINTRINSIC", "COMPLUS_ENABLEHWINTRINSIC")
                    for k in os.environ), "remove hardware overrides")
    out = opts.out.resolve()
    out.mkdir(parents=True)
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
    reader = build(out / "reader", "SumSites", Path(__file__).with_name("SumSites.cs.in").read_text("utf8"),
                   "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    images = checked_images(opts.runtime.resolve())
    plain, audit = (opts.hosts.resolve() / (n + ".exe") for n in ("priority_plain", "bcl_audit_host"))
    result = {}
    for label, folder, pair in (("base", opts.base, source()), ("sweep", opts.sweep, sweep(opts.width))):
        data = verify_case(out / label, folder.resolve(), *pair, reader, opts.width, images, plain, audit)
        result[label] = data
        print(label, {k: v for k, v in data.items() if k != "sha256"})
    (out / "trace.json").write_text(json.dumps(result, indent=2), encoding="utf8")


if __name__ == "__main__":
    main()
