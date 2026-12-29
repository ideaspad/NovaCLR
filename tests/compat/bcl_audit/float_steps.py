"""Check original BitIncrement/BitDecrement, angle conversions and Single.IsEvenInteger.

Windows x64 .NET 10.0.14. Use --hosts DIR --runtime FX --out NEW
--phase baseline|prefer|removed. The reference process supplies raw bits only.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from classification_cases import children, PREDICATES
from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from float_bits import INFINITY, check_patterns
from float_cases import TARGETS as CASTS
from math_cases import choose
from migration import require
from minmax_cases import OBSERVERS, ORACLE
from observer_cases import PATTERNS
from scalar_cases import framework, reference


# Tokens identify the reference implementation for the audited build only.
STEPS = {
    "Double_BitDecrement": ("0600126C", "0000110D"),
    "Double_BitIncrement": ("0600126D", "0000120D"),
    "Math_BitDecrement": ("06000642", "0000110D"),
    "Math_BitIncrement": ("06000643", "0000120D"),
    "Single_BitDecrement": ("06001DF4", "0000110C"),
    "Single_BitIncrement": ("06001DF5", "0000120C"),
    "MathF_BitDecrement": ("060006B7", "0000110C"),
    "MathF_BitIncrement": ("060006B8", "0000120C"),
    "Double_DegreesToRadians": ("060012C0", "0000520D"),
    "Double_RadiansToDegrees": ("060012C1", "0000530D"),
    "Single_DegreesToRadians": ("06001E48", "0000520C"),
    "Single_RadiansToDegrees": ("06001E49", "0000530C"),
    "Single_IsEvenInteger": ("06001E22", "00003B0C"),
}
CONTROLS = {"Double_IsEvenInteger": ("0600129A", "00003B0D")}
SAMPLES = {
    32: PATTERNS[32] + (0x3F800000, 0xBF800000, 0x40000000, 0xC0000000, 0x40400000,
                        0x4AFFFFFF, 0x4B000000, 0x4B000001, 0xCB7FFFFF, 0x4B800000),
    64: PATTERNS[64] + (0x3FF0000000000000, 0xBFF0000000000000, 0x4000000000000000, 0xC000000000000000,
                        0x4008000000000000, 0x432FFFFFFFFFFFFF, 0x4330000000000000, 0x4330000000000001,
                        0xC33FFFFFFFFFFFFF, 0x4340000000000000),
}


def shape(key):
    owner, op = key.split("_")
    single = owner in ("MathF", "Single")
    kind, width, tag = ("Single", 32, "0C") if single else ("Double", 64, "0D")
    result = "02" if op == "IsEvenInteger" else tag
    return kind, width, "0001" + result + tag


def methods():
    for key in STEPS | CONTROLS:
        kind, width, _ = shape(key)
        cast = "int" if width == 32 else "long"
        predicate = key.endswith("_IsEvenInteger")
        modes = ("direct", "chain", "repeat") if key in STEPS else ("control",)
        for start in range(0, len(SAMPLES[width]), len(INPUTS)):
            raw = choose([f"unchecked(({cast})0x{n:X}UL)" for n in SAMPLES[width][start:start+5]])
            setup = f"var a = BitConverter.Int{width}BitsTo{kind}({raw});"
            for route in modes:
                target = "Bridge." + key if route == "chain" else key.replace("_", ".")
                result = f"{target}(a)"
                if predicate:
                    expr = f"({result} ? 1 : 0)"
                    if route == "repeat":
                        expr = f"{expr} + 2 * {expr}"
                else:
                    if route == "repeat":
                        result = f"{target}({result})"
                    expr = f"BitConverter.ToInt{width}(BitConverter.GetBytes({result}), 0)"
                for word in ("Lo", "Hi") if width == 64 and not predicate else ("Lo",):
                    name = f"{route}_{key}_{start}_{word}"
                    value = expr if word == "Lo" else f"((ulong){expr} >> 32)"
                    body = f"public static int {name}(int x) {{ {setup} return unchecked((int){value}); }}"
                    yield name, (route, key, start, word), body


def prepare(out):
    for library, source in (("Leaf", None), ("Bridge", "Leaf")):
        body = []
        for key in STEPS:
            kind, _, _ = shape(key)
            result = "bool" if key.endswith("_IsEvenInteger") else kind
            target = "Leaf." + key if source else key.replace("_", ".")
            body.append(f"public static {result} {key}({kind} a) => {target}(a);")
        code = f"using System;\npublic static class {library} {{\n" + "\n".join(body) + "\n}"
        build(out / library, library, code, PROJECT + (reference(source, source) if source else ""))
    entries = list(methods())
    source = "\n".join(["using System;", "using System.Reflection;", "public static class Entry {",
                        *(row[2] for row in entries), ORACLE,
                        *(f"        Write(nameof({name}), {name});" for name, _, _ in entries), "    }", "}"])
    caller = build(out / "caller", "FloatSteps", source, "<OutputType>Exe</OutputType>" + PROJECT +
                   reference("Bridge", "Bridge"))
    result = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, check=True, timeout=120)
    (out / "oracle.tsv").write_bytes(result.stdout)
    (out / "sites.tsv").write_bytes(result.stderr)
    return read_fixture(out)


def read_fixture(out):
    caller = out / "caller/bin/Release/net10.0/FloatSteps.dll"
    core, *metadata = (out / "sites.tsv").read_text(encoding="utf8").splitlines()
    require(digest(Path(core)) == CORE, "wrong CoreLib")
    specs = {name: data for name, data, _ in methods()}
    rows, sites = {}, defaultdict(list)
    for line in (out / "oracle.tsv").read_text(encoding="ascii").splitlines():
        owner, name, *values = line.split("\t")
        require(owner == "Entry" and name not in rows and len(values) == 5, "unexpected result")
        rows[name] = list(map(int, values))
    for line in metadata:
        name, *fields = line.split("\t")
        sites[name].append(fields)
    require(len(specs) == 406 and list(rows) == list(specs) and len(sites) == 432, "wrong wrapper inventory")
    return [caller, caller.with_name("Bridge.dll"), caller.with_name("Leaf.dll")], specs, sites, rows


def oracle_bits(rows, name, index):
    low = rows[name[:-2] + "Lo"][index] & 0xffffffff
    if name[:-2] + "Hi" not in rows:
        return low
    return low | ((rows[name[:-2] + "Hi"][index] & 0xffffffff) << 32)


def inspect_bits(folder, specs, rows):
    for width, samples in SAMPLES.items():
        check_patterns(width, samples, 35)
    table = ["entry\tinput\toracle"]
    for name, (route, key, start, word) in specs.items():
        if word != "Lo":
            continue
        _, width, _ = shape(key)
        for index, sample in enumerate(SAMPLES[width][start:start+5]):
            value = oracle_bits(rows, name, index)
            if key.endswith("_IsEvenInteger"):
                require(value in (0, 3 if route == "repeat" else 1), "non-Boolean oracle")
            elif width == 64:
                require(name[:-2] + "Hi" in rows, "missing high word")
            table.append(f"{name}\t{sample:0{width//4}X}\t{value:0{width//4}X}")
    require(len(table) == 1401, "incomplete input matrix")
    (folder / "bits.tsv").write_text("\n".join(table) + "\n", encoding="ascii")


def step_children(entry, key, sample):
    """Expected nested calls for a single invocation in the pinned CoreLib."""
    kind, width, _ = shape(key)
    owner, op = key.split("_")
    token = STEPS[key][0]
    single = width == 32
    if op == "IsEvenInteger":
        # Single performs the same Abs and UInt32 conversion calls at the
        # same offsets as IsNormal. Its integer tests are in the method body.
        require(single, "Double.IsEvenInteger is a native control")
        return children(entry, token, kind, "IsNormal")
    if op in ("DegreesToRadians", "RadiansToDegrees"):
        return []
    if owner == kind:
        target = ("MathF" if single else "Math") + "_" + op
        body = STEPS[target][0]
        frame = [entry, CORE, token, "IL_0001", body, CORE, body, "System." + target.replace("_", "::")]
        return [frame + ["enter"], *step_children(entry, target, sample), frame + ["return"]]

    def frame(offset, child, name):
        return [entry, CORE, token, offset, child, CORE, child, "System." + name]

    def bits(offset, reverse=False):
        alias = "Bits" + kind if reverse else kind + "Bits"
        _, _, method, child, _, _, spec = CASTS[alias]
        conversion = frame(offset, child, method.replace(".", "::"))
        return [conversion + ["enter"], [entry, CORE, child, "IL_0001", spec, CORE, "06008369",
                                         "System.Runtime.CompilerServices.Unsafe::BitCast", "service"],
                conversion + ["return"]]

    def predicate(offset, name, child):
        row = frame(offset, child, kind + "::" + name)
        return [row + ["enter"], *children(entry, child, kind, name), row + ["return"]]

    events = bits("IL_0001")
    events.extend(predicate("IL_0008", "IsFinite", PREDICATES["IsFinite"][0 if single else 1]))
    sign = 1 << (width - 1)
    # Non-finite inputs and one sign of zero return before IsNegative.
    if (sample & (sign - 1)) >= INFINITY[width] or sample == (sign if op == "BitIncrement" else 0):
        return events
    negative, convert = {
        "MathF_BitDecrement": ("IL_0029", "IL_003B"),
        "MathF_BitIncrement": ("IL_002E", "IL_0040"),
        "Math_BitDecrement": ("IL_0035", "IL_0049"),
        "Math_BitIncrement": ("IL_003E", "IL_0052"),
    }[key]
    # IsNegative and IsPositive share the same signed BitConverter edge.
    child = "06001D97" if single else "0600120F"
    test = frame(negative, child, kind + "::IsNegative")
    events.extend([test + ["enter"], *children(entry, child, kind, "IsPositive"), test + ["return"]])
    events.extend(bits(convert, reverse=True))
    return events


def expected(selected, specs, sites, images, linked):
    dispatch, events = [], []
    for name in selected:
        route, key, start, _ = specs[name]
        kind, width, signature = shape(key)
        entry = "Entry::" + name
        token, handler = (STEPS | CONTROLS)[key]
        calls = sites[entry]
        load, pack, read = OBSERVERS[kind[0]]
        observers = {0: load}
        if not key.endswith("_IsEvenInteger"):
            observers.update({len(calls)-2: pack, len(calls)-1: read})
        require(len(calls) == len(observers) + (2 if route == "repeat" else 1), "wrong caller shape")
        for index, sample in enumerate(SAMPLES[width][start:start+5]):
            for i, outer in enumerate(calls):
                caller, site, raw, method, target, sig = outer
                dispatch.append([entry, site, "28", raw, entry, caller])
                if i in observers:
                    observer, child, shape_bytes, code = observers[i]
                    require((target, method, sig) == ("System.BitConverter::" + observer, child, shape_bytes),
                            "unexpected observer")
                    dispatch.append([entry, site, "100A3", code, entry, caller])
                    continue
                source, current, frames = images[0], outer, []
                if route == "chain":
                    require(linked, "foreign chain requires original binding")
                    for library, image in zip(("Bridge", "Leaf"), images[1:], strict=True):
                        wrapper = library + "::" + key
                        inner, = sites[wrapper]
                        require(current[3:] == [inner[0], wrapper, signature], "wrong chain identity")
                        frames.append([entry, source, *current[:3], image, *current[3:5]])
                        source, current = image, inner
                require(current[3:] == [token, "System." + key.replace("_", "::"), signature],
                        "wrong floating-point declaration")
                if not linked:
                    dispatch.append([entry, site, "100E5", handler, entry, caller])
                    continue
                dispatch.append([target, site, "20000", method, entry, caller])
                frames.append([entry, source, *current[:3], CORE, *current[3:5]])
                if route == "repeat" and i == 2 and not key.endswith("_IsEvenInteger"):
                    # The inner result is independently observed by the one-call reference.
                    sample = oracle_bits(selected, name.replace("repeat_", "direct_", 1), index)
                events.extend(f + ["enter"] for f in frames)
                events.extend(step_children(entry, key, sample))
                events.extend(f + ["return"] for f in reversed(frames))
    return dispatch, events


def run(hosts, runtime, out, phase, dlls, specs, sites, rows):
    fx = framework(runtime)
    caller, bridge, leaf = dlls
    inputs = [*dlls, *fx, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe",
              out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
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
        ("control", control, fx, "legacy"),
        ("restored", direct, fx[::-1], full),
    ]
    for label, selected, dependencies, route in jobs:
        actual, dispatch, managed = invoke(hosts, out, label, dependencies, caller, selected)
        for name, values in selected.items():
            require([actual[name, x] for x in INPUTS] == answers(name, values, route),
                    f"{label} status or result bits differ: {name}")
        wanted, frames = ([], []) if route == "reject" else expected(selected, specs, sites, images, route == "managed")
        events = [s.split("\t") for s in managed.read_text(encoding="utf8").splitlines()]
        require(dispatch == wanted, label + " wrong secondary dispatch")
        require(events == frames, label + " wrong managed frames")
        print("PASS", phase, label, route, len(actual), "rows", len(dispatch), "dispatch", len(events), "events",
              flush=True)
    require(all(digest(path) == value for path, value in hashes.items()), "changed input")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--phase", choices=("baseline", "prefer", "removed"), required=True)
    args = parser.parse_args()
    args.out = args.out.resolve()
    args.out.mkdir(parents=True)
    fixture = prepare(args.out)
    inspect_bits(args.out, fixture[1], fixture[3])
    run(args.hosts, args.runtime, args.out, args.phase, *fixture)
