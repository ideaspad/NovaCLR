"""Check floating-point extrema on Windows x64 .NET 10.0.14.

Run with --hosts DIR --runtime FX --out NEW --phase baseline|prefer|removed.
Default --family native reproduces batch 18 with native Number controls.
Use --family number with managed Native controls.
Use --family magnitude for Math/MathF/Single/Double magnitude overloads.
The .NET process is the independent bit-pattern oracle. Both NovaCLR hosts
consume the same wrappers and the audit host must also match the full trace.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from float_bits import INFINITY, check_patterns
from magnitude_cases import CASES as MAGNITUDE_PAIRS, ROOTS as MAGNITUDE, magnitude_children
from migration import require
from minmax_cases import OBSERVERS, ORACLE, PAIRS, extrema_events, patterns, wrappers
from scalar_cases import framework, reference


NATIVE = {
    "S_Single_MinNative": ("06001E16", "00005C0C"),
    "S_Single_MaxNative": ("06001E13", "00005D0C"),
    "D_Double_MinNative": ("0600128E", "00005C0D"),
    "D_Double_MaxNative": ("0600128B", "00005D0D"),
}
NUMBER = {
    "S_Single_MinNumber": ("06001E17", "0000450C"),
    "S_Single_MaxNumber": ("06001E14", "0000440C"),
    "D_Double_MinNumber": ("0600128F", "0000450D"),
    "D_Double_MaxNumber": ("0600128C", "0000440D"),
}


def prepare(out, family="native"):
    if family == "magnitude":
        targets, controls, cases = MAGNITUDE, {}, MAGNITUDE_PAIRS
    else:
        targets, controls = (NUMBER, NATIVE) if family == "number" else (NATIVE, NUMBER)
        cases = PAIRS
    libraries = {"Leaf": [], "Bridge": []}
    entries, writes, specs = [], [], {}
    for key in targets | controls:
        tag, owner, op = key.split("_")
        kind = "float" if tag == "S" else "double"
        routes = ("control",)
        if key in targets:
            routes = ("direct", "chain", "repeat")
            decl = f"public static {kind} {key}({kind} a, {kind} b)"
            libraries["Leaf"].append(f"{decl} => {owner}.{op}(a, b);")
            libraries["Bridge"].append(f"{decl} => Leaf.{key}(a, b);")
        for route in routes:
            target = f"Bridge.{key}" if route == "chain" else f"{owner}.{op}"
            for start in range(0, len(cases), len(INPUTS)):
                pairs = cases[start:start+len(INPUTS)]
                for word, body in wrappers(tag, target, pairs, route == "repeat"):
                    name = f"{route}_{key}_{start}_{word}"
                    entries.append(f"    public static int {name}(int x) {{ {body} }}")
                    writes.append(f"        Write(nameof({name}), {name});")
                    specs[name] = (route, key, start, word)
    for name, body in libraries.items():
        code = f"using System;\npublic static class {name} {{\n" + "\n".join(body) + "\n}"
        build(out / name, name, code, PROJECT + (reference("Leaf", "Leaf") if name == "Bridge" else ""))
    source = "\n".join(["using System;", "using System.Reflection;", "public static class Entry {",
                        *entries, ORACLE, *writes, "    }", "}"])
    assembly = "Magnitude" if family == "magnitude" else "NativeExtrema"
    caller = build(out / "caller", assembly, source, "<OutputType>Exe</OutputType>" + PROJECT +
                   reference("Bridge", "Bridge"))
    run = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         capture_output=True, check=True, timeout=90)
    (out / "oracle.tsv").write_bytes(run.stdout)
    (out / "sites.tsv").write_bytes(run.stderr)
    core, *metadata = run.stderr.decode("utf8").splitlines()
    require(digest(Path(core)) == CORE, "wrong oracle CoreLib")
    rows, sites = {}, defaultdict(list)
    for line in run.stdout.decode("ascii").splitlines():
        owner, name, *values = line.split("\t")
        require(owner == "Entry" and name not in rows and len(values) == 5, "duplicate or incomplete result")
        rows[name] = list(map(int, values))
    for line in metadata:
        name, *fields = line.split("\t")
        sites[name].append(fields)
    count, site_count = (324, 348) if family == "magnitude" else (96, 104)
    require(len(specs) == count and list(rows) == list(specs) and len(sites) == site_count, "wrong wrapper inventory")
    return [caller, caller.with_name("Bridge.dll"), caller.with_name("Leaf.dll")], specs, sites, rows


def oracle_bits(rows, name, index):
    value = rows[name[:-2] + "Lo"][index] & 0xffffffff
    if "_D_" in name:
        value |= (rows[name[:-2] + "Hi"][index] & 0xffffffff) << 32
    return value


def equal_inputs(tag, a, b):
    # IL beq.s compares signed zeros equal and NaNs unordered, even with identical payloads.
    width = 32 if tag == "S" else 64
    mask = (1 << (width - 1)) - 1
    return (a & mask) <= INFINITY[width] and (a == b or ((a | b) & mask) == 0)


def check_bits(out, specs, rows, family="native"):
    # Observe both words of every 64-bit result, without converting a NaN
    # through a Python float. Derive the expected words only from the oracle.
    require(len(set(PAIRS)) == len(PAIRS) == 20 and {"zZ", "Zz", "sS", "Ss", "qQ", "Qq"} <= set(PAIRS),
            "missing NaN payload or signed zero controls")
    cases = MAGNITUDE_PAIRS if family == "magnitude" else PAIRS
    if family == "magnitude":
        require(len(cases) == len(set(cases)) == 30, "missing magnitude pairs")
    for tag, width in (("S", 32), ("D", 64)):
        raw = patterns(tag)
        check_patterns(width, {raw[k] for pair in cases for k in pair}, 12)
    table = ["entry\tcase\tleft\tright\toracle"]
    for name, (_, key, start, word) in specs.items():
        if word == "Hi":
            continue
        raw = patterns(key[0])
        width = 16 if key[0] == "D" else 8
        for index, pair in enumerate(cases[start:start+5]):
            value = oracle_bits(rows, name, index)
            a, b = (raw[side] for side in pair)
            require(value in (a, b), "unexpected oracle bit pattern")
            table.append(f"{name}\t{pair}\t{a:0{width}X}\t{b:0{width}X}\t{value:0{width}X}")
    (out / "bits.tsv").write_text("\n".join(table) + "\n", encoding="ascii")


def trace(selected, specs, sites, images, managed):
    dispatch, events = [], []
    for name in selected:
        entry = "Entry::" + name
        route, key, start, _ = specs[name]
        tag, owner, op = key.split("_")
        sig = "0002" + ("0C" if tag == "S" else "0D") * 3
        token, handler = (NATIVE | NUMBER | MAGNITUDE)[key]
        cases = MAGNITUDE_PAIRS if key in MAGNITUDE else PAIRS
        calls = sites[entry]
        require(len(calls) == (6 if route == "repeat" else 5), "wrong caller arity")
        load, pack, read = OBSERVERS[tag]
        observers = {0: load, 1: load, len(calls)-2: pack, len(calls)-1: read}
        raw_bits = patterns(tag)
        for index, pair in enumerate(cases[start:start + len(INPUTS)]):
            for i, call in enumerate(calls):
                caller, site, raw, method, target, signature = call
                dispatch.append([entry, site, "28", raw, entry, caller])
                if i in observers:
                    observer, expected, shape, code = observers[i]
                    require((target, method, signature) == ("System.BitConverter::" + observer, expected, shape),
                            "unexpected bit observer")
                    dispatch.append([entry, site, "100A3", code, entry, caller])
                    continue
                source, current = images[0], call
                frames = []
                if route == "chain":
                    require(managed, "chain requires linked frames")
                    for kind, image in zip(("Bridge", "Leaf"), images[1:], strict=True):
                        wrapper = kind + "::" + key
                        child, = sites[wrapper]
                        require(current[3:] == [child[0], wrapper, sig], "wrong wrapper identity")
                        frames.append([entry, source, *current[:3], image, *current[3:5]])
                        source, current = image, child
                require(current[3:] == [token, f"System.{owner}::{op}", sig], "wrong extrema signature")
                if not managed:
                    dispatch.append([entry, site, "100E5", handler, entry, caller])
                    continue
                dispatch.append([target, site, "20000", method, entry, caller])
                frames.append([entry, source, *current[:3], CORE, *current[3:5]])
                left, right = (raw_bits[c] for c in pair)
                if route == "repeat" and i == 3:
                    # The outer call takes the inner result as its left argument.
                    # Read its bits from the independent, single-call .NET oracle.
                    left = oracle_bits(selected, name.replace("repeat_", "direct_", 1), index)
                if key in NUMBER:
                    events.extend(extrema_events(entry, tag, equal_inputs(tag, left, right), frames))
                    continue
                events.extend(frame + ["enter"] for frame in frames)
                if key in MAGNITUDE:
                    events.extend(magnitude_children(entry, key, left, right))
                events.extend(frame + ["return"] for frame in reversed(frames))
    return dispatch, events


def run(hosts, runtime, out, phase, dlls, specs, sites, rows, family="native"):
    fx = framework(runtime)
    caller, bridge, leaf = dlls
    inputs = [*dlls, *fx, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe",
              out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    if family == "magnitude":
        inputs.append(Path(__file__).with_name("magnitude_cases.py"))
    hashes = {path: digest(path) for path in inputs}
    images = [hashes[path] for path in dlls]
    (out / "inputs.sha256").write_text("".join(f"{h}  {p.name}\n" for p, h in hashes.items()), encoding="utf8")
    direct = {k: row for k, row in rows.items() if specs[k][0] in ("direct", "repeat")}
    chain = {k: row for k, row in rows.items() if specs[k][0] == "chain"}
    control = {k: row for k, row in rows.items() if specs[k][0] == "control"}
    full = "legacy" if phase == "baseline" else "managed"
    absent = "reject" if phase == "removed" else "legacy"
    jobs = [
        ("direct", direct, fx, full),
        ("chain", chain, [bridge, leaf, *fx], "reject" if phase == "baseline" else "managed"),
        ("missing-leaf", chain, [bridge, *fx], "reject"),
        ("missing-bridge", chain, [leaf, *fx], "reject"),
        ("chain-only", chain, [bridge, leaf], "reject"),
        ("missing-core", direct, fx[:1], "legacy" if phase == "baseline" else "reject"),
        ("missing-facade", direct, fx[1:], absent),
        ("absent", direct, [], absent),
    ]
    if family != "magnitude":
        jobs.append(("control", control, fx, "managed" if family == "number" else "legacy"))
    jobs.append(("restored", direct, fx[::-1], full))
    for label, selected, dependencies, route in jobs:
        actual, dispatch, managed = invoke(hosts, out, label, dependencies, caller, selected)
        for name, values in selected.items():
            require([actual[name, x] for x in INPUTS] == answers(name, values, route),
                    f"{label} status or result bits differ: {name}")
        wanted, expected = ([], []) if route == "reject" else trace(selected, specs, sites, images, route == "managed")
        events = [s.split("\t") for s in managed.read_text(encoding="utf8").splitlines()]
        require(dispatch == wanted, label + " wrong secondary dispatch")
        require(events == expected, label + " wrong managed frames")
        print("PASS", phase, label, route, len(actual), "rows", len(dispatch), "dispatch", len(events), "events",
              flush=True)
    require(all(digest(path) == value for path, value in hashes.items()), "changed input")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--phase", choices=("baseline", "prefer", "removed"), required=True)
    parser.add_argument("--family", choices=("native", "number", "magnitude"), default="native")
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    fixture = prepare(args.out, args.family)
    check_bits(args.out, fixture[1], fixture[3], args.family)
    run(args.hosts, args.runtime, args.out, args.phase, *fixture, family=args.family)
