"""Check the CoreLib Char predicate paths on Windows x64, .NET 10.0.14.

Run char_cases.py --hosts HOSTS --runtime FX --out NEW [--phase removed].
Each phase requires its own build. The phase only selects expected results and traces.
The original phase checks the first twelve migrations with native hex predicates.
Use hex-prefer for the intermediate build and removed once all fifteen require IL.
Use --prior-indexed with older removed-phase hosts that still dispatch String overloads natively.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from float_cases import ORACLE
from math_cases import choose
from migration import require
from scalar_cases import framework, reference


# Locked implementation MethodDef, prior CharOp id and original nested call sites.
TARGETS = {
    "IsAscii": ("06000E19", 1, ()),
    "IsAsciiDigit": ("06000E2F", 2, ((5, "IsBetween"),)),
    "IsAsciiLetter": ("06000E2C", 6, ()),
    "IsAsciiLetterLower": ("06000E2D", 7, ((5, "IsBetween"),)),
    "IsAsciiLetterOrDigit": ("06000E30", 8, ((1, "IsAsciiLetter"), (11, "IsBetween"))),
    "IsAsciiLetterUpper": ("06000E2E", 9, ((5, "IsBetween"),)),
    "IsBetween": ("06000E35", 10, ()),
    "IsControl": ("06000E57", 11, ()),
    "IsHighSurrogate": ("06000E70", 13, ((11, "IsBetween"),)),
    "IsLowSurrogate": ("06000E72", 16, ((11, "IsBetween"),)),
    "IsSurrogate": ("06000E65", 21, ((11, "IsBetween"),)),
    "IsSurrogatePair": ("06000E75", 22, ()),
}
# Keep TARGETS as the original twelve used by the historical Priority audit.
HEX = {
    "IsAsciiHexDigit": ("06000E31", 3, "06002B4B", "IsHexChar"),
    "IsAsciiHexDigitLower": ("06000E33", 4, "06002B4D", "IsHexLowerChar"),
    "IsAsciiHexDigitUpper": ("06000E32", 5, "06002B4C", "IsHexUpperChar"),
}
PREDICATES = {**TARGETS, **{name: (token, old, ()) for name, (token, old, _, _) in HEX.items()}}
# Include ASCII/Latin-1 controls, both sides of letter and digit boundaries, first/last
# surrogates of each kind, and a non-BMP input truncated by the caller's conv.u2.
UNITS = (0, 31, 32, 127, 128, 159, 160, 47, 48, 57, 58, 64, 65, 90, 91, 96, 97, 122, 123, 255,
         0xD7FF, 0xD800, 0xDBFF, 0xDC00, 0xDFFF, 0xE000, 0xFFFF, 0x10041, -1, -65536)
HEX_UNITS = UNITS + (69, 70, 71, 101, 102, 103, 0x70, 0xB0, 0xFF10, 0xFF21)


def arity(op):
    return {"IsBetween": 3, "IsSurrogatePair": 2}.get(op, 1)


def arguments(op, first):
    units = HEX_UNITS if op in HEX else UNITS
    samples = units[first:first+5]
    columns = [samples]
    if op == "IsSurrogatePair":
        columns.append((0xDBFF, 0xDC00, 0xDFFF, 0xD800, 0xE000))
    if op == "IsBetween":
        # Include equal and reversed bounds. Do not replace the reference with an ordered-range test.
        columns.extend([(0, 65, 90, samples[3], 0xFFFF), (0xFFFF, 90, 65, samples[3], 0)])
    return ", ".join("unchecked((char)(" + choose(list(map(str, col))) + "))" for col in columns)


def prepare(out):
    wrappers, mismatched, methods, checks, names = [], [], [], [], []
    for op in PREDICATES:
        names_in = "abc"[:arity(op)]
        params = ", ".join("char " + n for n in names_in)
        wrappers.append(f"public static bool {op}({params}) => char.{op}({', '.join(names_in)});")
        mismatched.append(f"public static bool {op}({params.replace('char', 'ushort')}) => a == 0;")
        checks.append(f'        Sites(typeof(CharBridge), "{op}");')
        for first in range(0, len(HEX_UNITS if op in HEX else UNITS), 5):
            for mode in ("Direct", "Foreign", "Repeat"):
                name = f"{mode}_{op}_{first}"
                owner = "CharBridge" if mode == "Foreign" else "char"
                args = arguments(op, first)
                call = f"({owner}.{op}({args}) ? 1 : 0)"
                expr = call + " + 2 * " + call if mode == "Repeat" else call
                methods.append(f"public static int {name}(int x) => {expr};")
                checks.append(f"        Row(nameof({name}), {name});")
                names.append(name)

    def library(folder, source):
        body = "\n".join(["public static class CharBridge {", *source, "}"])
        return build(out / folder, "CharBridge", body, PROJECT)

    bridge, mismatch = library("bridge", wrappers), library("wrong", mismatched)
    code = "\n".join(["using System;", "public static class Entry {", *methods, ORACLE, *checks, "    }", "}"])
    caller = build(out / "caller", "CharClient", code,
                   "<OutputType>Exe</OutputType>" + PROJECT + reference("CharBridge", "bridge"))
    require(digest(caller.with_name(bridge.name)) == digest(bridge) != digest(mismatch), "bridge identity")
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          cwd=out, capture_output=True, timeout=90, check=True)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    core_path, *metadata = proc.stderr.decode("utf8").splitlines()
    require(digest(Path(core_path)) == CORE, "oracle CoreLib drift")
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    sites = defaultdict(list)
    for line in metadata:
        name, *fields = line.split("\t")
        sites[name].append(fields)
    lines = [s.split("\t") for s in proc.stdout.decode("ascii").splitlines()]
    require([r[:2] for r in lines] == [["Entry", n] for n in names] and len(lines) == 288, "oracle inventory")
    rows = {r[1]: list(map(int, r[2:])) for r in lines}
    require(set(sites) == set(PREDICATES) | set(rows), "site inventory")
    for op, (token, _, _) in PREDICATES.items():
        inner, = sites[op]
        sig = f"00{arity(op):02X}02" + "03" * arity(op)
        require(inner[3:] == [token, "System.Char::" + op, sig], "incorrect bridge site " + op)
    for name in names:
        mode, op, _ = name.split("_")
        inner, = sites[op]
        target = [inner[0], "CharBridge::" + op, inner[-1]] if mode == "Foreign" else inner[3:]
        require([r[3:] for r in sites[name]] == [target] * (2 if mode == "Repeat" else 1), "wrong site " + name)
    return caller, bridge, mismatch, rows, sites


def hex_events(entry, op):
    caller, _, child, method = HEX[op]
    step = [entry, CORE, caller, "IL_0001", child, CORE, child, "System.HexConverter::" + method]
    return [step + ["enter"], step + ["return"]]


def witness(name, route, sites, client, library):
    if route == "reject":
        return [], []
    dispatch, events = [], []
    mode, op, _ = name.split("_")
    entry = "Entry::" + name
    for method, il, raw, token, owner, _ in sites[name]:
        dispatch.append([entry, il, "28", raw, entry, method])
        if route == "legacy":
            dispatch.append([entry, il, "1005E", f"{PREDICATES[op][1]:08X}", entry, method])
            continue
        dispatch.append([owner, il, "20000", token, entry, method])
        foreign = mode == "Foreign"
        frames = [[entry, client, method, il, raw, library if foreign else CORE, token, owner]]
        if foreign:
            inner, = sites[op]
            frames.append([entry, library, *inner[:3], CORE, *inner[3:5]])
        events.extend(f + ["enter"] for f in frames)
        if op in HEX:
            events.extend(hex_events(entry, op))
        for offset, callee in PREDICATES[op][2]:
            child = TARGETS[callee][0]
            step = [entry, CORE, TARGETS[op][0], f"IL_{offset:04X}", child, CORE, child, "System.Char::" + callee]
            events.extend([step + ["enter"], step + ["return"]])
        events.extend(f + ["return"] for f in reversed(frames))
    return dispatch * len(INPUTS), events * len(INPUTS)


def batches(rows, phase, fx, bridge, mismatch):
    direct = {k: v for k, v in rows.items() if k.startswith("Direct_")}
    foreign = {k: v for k, v in rows.items() if k.startswith("Foreign_")}
    repeat = {k: v for k, v in rows.items() if k.startswith("Repeat_")}
    route = "legacy" if phase == "baseline" else "managed"
    via = "reject" if phase == "baseline" else "managed"
    yield "direct", direct, fx, route
    yield "repeat", repeat, fx, route
    yield "foreign", foreign, [bridge, *fx], via
    fallback = "legacy" if phase in ("baseline", "prefer") else "reject"
    yield "absent", direct, [], fallback
    yield "no-core", direct, fx[:1], "legacy" if phase == "baseline" else "reject"
    yield "no-facade", direct, fx[1:], fallback
    yield "no-bridge", foreign, fx, "reject"
    yield "bridge-only", foreign, [bridge], "reject"
    yield "mismatch", {**foreign, **direct}, [mismatch, *fx], route
    yield "restored", foreign, [*fx[::-1], bridge], via


def hex_route(phase, label, foreign=False):
    if phase in ("baseline", "original"):
        return "reject" if foreign else "legacy"
    if label in ("absent", "bridge-only", "no-facade") and phase in ("prefer", "hex-prefer"):
        return "reject" if foreign else "legacy"
    if foreign:
        return "managed" if label in ("foreign", "restored") else "reject"
    return "reject" if label in ("absent", "bridge-only", "no-facade", "no-core") else "managed"


def accessor_events(entry, method, il, raw, client, target):
    name = "System.String::" + ("get_Length" if target == "060009E2" else "get_Chars")
    row = [entry, client, method, il, raw, CORE, target, name]
    events = [row + ["enter"]]
    if target == "060009E1":
        events.append([entry, CORE, target, "IL_0016", "2B0001BF", CORE, "06008364",
                       "System.Runtime.CompilerServices.Unsafe::Add", "service"])
    return events + [row + ["return"]]


def indexed_prefix(entry, method, il, raw, client, op, root, error):
    """Shared null and index checks, including the exact exception path."""
    outer = [entry, client, method, il, raw, CORE, root, "System.Char::" + op]
    events = [outer + ["enter"]]
    if error != "null":
        events.extend(accessor_events(entry, root, "IL_000C", "060009E2", CORE, "060009E2"))
    if error is None:
        return events
    require(error in ("null", "range"), "invalid exception case")
    if error == "null":
        at, helper, ctor, exc = "IL_0005", "06002473", "06000C95", "ArgumentNullException"
    else:
        at, helper, ctor, exc = "IL_0015", "06002475", "06000C9F", "ArgumentOutOfRangeException"
    throw = [entry, CORE, root, at, helper, CORE, helper, "System.ThrowHelper::Throw" + exc]
    name = [entry, CORE, helper, "IL_0001", "060024BD", CORE, "060024BD", "System.ThrowHelper::GetArgumentName"]
    construct = [entry, CORE, helper, "IL_0006", ctor, CORE, ctor, "System." + exc + "::.ctor"]
    raised = [entry, CORE, helper, "IL_000B", "00000000", CORE, helper, throw[-1], "throw"]
    return events + [throw + ["enter"], name + ["enter"], name + ["return"], construct + ["service"],
                     raised, throw + ["unwind"], outer + ["unwind"]]


INDEXED = {
    "IsControl": "06000E58", "IsHighSurrogate": "06000E71", "IsLowSurrogate": "06000E73",
    "IsSurrogate": "06000E66", "IsSurrogatePair": "06000E74",
}


def indexed_predicate_events(entry, method, il, raw, client, op, last=False, error=None):
    root = INDEXED[op]
    events = indexed_prefix(entry, method, il, raw, client, op, root, error)
    if error:
        return events
    outer = events[0][:-1]
    pair = op == "IsSurrogatePair"
    if pair:
        events.extend(accessor_events(entry, root, "IL_001E", "060009E2", CORE, "060009E2"))
    if not pair or not last:
        for offset in (["IL_0027", "IL_0030"] if pair else ["IL_001C"]):
            events.extend(accessor_events(entry, root, offset, "060009E1", CORE, "060009E1"))
        token, _, children = TARGETS[op]
        call = [entry, CORE, root, "IL_0035" if pair else "IL_0021", token, CORE, token, "System.Char::" + op]
        events.append(call + ["enter"])
        for pc, name in children:
            child = TARGETS[name][0]
            row = [entry, CORE, token, f"IL_{pc:04X}", child, CORE, child, "System.Char::" + name]
            events.extend([row + ["enter"], row + ["return"]])
        events.append(call + ["return"])
    return events + [outer + ["return"]]


def check_neighbors(hosts, fx, out, phase, prior_indexed=False):
    # Same names with (String, Int32) and ConvertToUtf32(Char, Char) must
    # remain callable even if a neighboring hex predicate cannot bind.
    controls = {
        **{op: (token, TARGETS[op][1]) for op, token in INDEXED.items()},
        "IsAsciiHexDigit": ("06000E31", 3),
        "IsAsciiHexDigitLower": ("06000E33", 4), "IsAsciiHexDigitUpper": ("06000E32", 5),
        "ConvertToUtf32": ("06000E77", 29),
    }
    methods, checks, signatures = [], [], {}
    for op in controls:
        if op.startswith("IsAscii"):
            args = "unchecked((char)(x == 0 ? 'Z' : x == 1 ? 'a' : x == -1 ? 'F' : x == int.MinValue ? '9' : x))"
            signatures[op] = "00010203"
        elif op == "ConvertToUtf32":
            args = r"'\uD800', (char)(0xDC00 + (x & 1023))"
            signatures[op] = "0002080303"
        else:
            args = r'"\tA\uD800\uDC00\uDFFF", (x == 0 ? 0 : x == 1 ? 1 : x == -1 ? 2 : x == int.MinValue ? 3 : 4)'
            signatures[op] = "0002020E08"
        suffix = "" if op == "ConvertToUtf32" else " ? 1 : 0"
        methods.append(f"public static int {op}(int x) => char.{op}({args}){suffix};")
        checks.append(f"        Row(nameof({op}), {op});")
    code = "\n".join(["using System;", "public static class Entry {", *methods, ORACLE, *checks, "    }", "}"])
    caller = build(out / "neighbors", "CharNeighbors", code, "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, timeout=90, check=True)
    (out / "neighbors.oracle.tsv").write_bytes(proc.stdout)
    core, *records = proc.stderr.decode("utf8").splitlines()
    require(digest(Path(core)) == CORE, "neighbor CoreLib drift")
    lines = [s.split("\t") for s in proc.stdout.decode("ascii").splitlines()]
    rows = {r[1]: list(map(int, r[2:])) for r in lines}
    require(list(rows) == list(controls) and len(lines) == len(controls), "neighbor inventory")
    sites = {}
    for op, row in zip(controls, records, strict=True):
        name, method, il, raw, token, owner, sig = row.split("\t")
        target, old = controls[op]
        require([name, token, owner, sig] == [op, target, "System.Char::" + op, signatures[op]], "wrong neighbor")
        sites[name] = method, il, raw, token, owner, old
    for label, images in (("neighbors-absent", []), ("neighbors-full", fx)):
        actual, dispatch, managed = invoke(hosts, out, label, images, caller, rows)
        expected, frames = [], []
        for name, values in rows.items():
            route = hex_route(phase, "full" if images else "absent") if name in HEX else "legacy"
            if name in INDEXED and phase == "removed" and not prior_indexed:
                route = "managed" if images else "reject"
            require([actual[name, x] for x in INPUTS] == answers(name, values, route), "wrong neighbor " + name)
            if route == "reject":
                continue
            method, il, raw, token, owner, old = sites[name]
            entry = "Entry::" + name
            call = [entry, il, "28", raw, entry, method]
            reply = [entry, il, "1005E", f"{old:08X}", entry, method]
            if route == "managed":
                reply = [owner, il, "20000", token, entry, method]
                if name in INDEXED:
                    for i in range(len(INPUTS)):
                        frames.extend(indexed_predicate_events(entry, method, il, raw, digest(caller), name,
                                                               last=i == len(INPUTS) - 1))
                else:
                    root = [entry, digest(caller), method, il, raw, CORE, token, owner]
                    frames.extend([root + ["enter"], *hex_events(entry, name), root + ["return"]] * len(INPUTS))
            expected.extend([call, reply] * len(INPUTS))
        require(dispatch == expected, label + " neighbor binding")
        require([s.split("\t") for s in managed.read_text().splitlines()] == frames, label + " neighbor IL")
        print("PASS", label, len(actual), flush=True)


def verify(hosts, runtime, out, phase, prior_indexed=False):
    fx = framework(runtime)
    out.mkdir(parents=True)
    caller, bridge, mismatch, rows, sites = prepare(out)
    paths = [hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", *fx, caller, bridge, mismatch,
             out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    hashes = {p: digest(p) for p in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    summary = ["phase\tgroup\tpassed\tstatus5\tdispatch_rows\tmanaged_events"]
    for label, selected, images, route in batches(rows, phase, fx, bridge, mismatch):
        actual, dispatch, managed = invoke(hosts, out, label, images, caller, selected)
        events = [line.split("\t") for line in managed.read_text(encoding="ascii").splitlines()]
        expected_dispatch, expected_events = [], []
        passed = refused = 0
        for name, values in selected.items():
            mode = "reject" if label == "mismatch" and name.startswith("Foreign_") else route
            if name.split("_")[1] in HEX:
                mode = hex_route(phase, label, name.startswith("Foreign_"))
            want = answers(name, values, mode)
            require([actual[name, x] for x in INPUTS] == want, f"{label}/{name}: wrong status or result")
            if mode == "reject":
                refused += len(INPUTS)
            else:
                passed += len(INPUTS)
            pairs, frames = witness(name, mode, sites, hashes[caller], hashes[bridge])
            expected_dispatch.extend(pairs)
            expected_events.extend(frames)
        require(dispatch == expected_dispatch, label + " incorrect call site or binding")
        require(events == expected_events, label + " incorrect image, nested path or return")
        summary.append("\t".join(map(str, (phase, label, passed, refused, len(dispatch), len(events)))))
        print("PASS", summary[-1], flush=True)
    check_neighbors(hosts, fx, out, phase, prior_indexed)
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--phase", choices=("baseline", "prefer", "original", "hex-prefer", "removed"),
                        default="removed")
    parser.add_argument("--prior-indexed", action="store_true")
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.phase, args.prior_indexed)

