"""Single/Double.IsPow2 including the original software PopCount fallback.

Run on Windows x64 with --hosts DIR --runtime FX --out NEW
--phase baseline|prefer|removed. The ISA-specific Popcnt backend is unavailable.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from float_bits import check_patterns
from float_cases import ORACLE, TARGETS as CASTS
import float_steps
from math_cases import choose
from migration import require
from minmax_cases import OBSERVERS
from scalar_cases import framework, reference


POWERS = {
    "Single": ("06001DCB", "00002F0C", "0001020C", 32),
    "Double": ("06001243", "00002F0D", "0001020D", 64),
}


def samples(width):
    # Denormals with one or multiple bits in the low and high halves,
    # both signs, with particular attention to the binary64 upper word.
    sign = 1 << (width - 1)
    top = 1 << (22 if width == 32 else 51)
    extra = (2, 3, 4, 5, 7, 8, top - 1, top, top + 1, top | 16,
             sign | 2, sign | 3, sign | top, sign | (top + 1), sign | (top - 1))
    values = float_steps.SAMPLES[width] + extra
    check_patterns(width, values, 50)
    return values


def prepare(out):
    def library(folder, mismatch):
        code = ["using System;", "public static class PowerBridge {"]
        for kind in POWERS:
            if mismatch:
                arg = "uint" if kind == "Single" else "ulong"
                code.append(f"public static bool Test{kind}({arg} a) => a != 0;")
            else:
                code.append(f"public static bool Test{kind}({kind} a) => {kind}.IsPow2(a);")
        return build(out / folder, "PowerBridge", "\n".join([*code, "}"]), PROJECT)

    bridge = library("bridge", False)
    wrong = library("wrong", True)
    methods = ["using System;", "public static class Entry {"]
    writers = []
    for kind, (_, _, _, width) in POWERS.items():
        writers.append(f'        Sites(typeof(PowerBridge), "Test{kind}");')
        values = samples(width)
        cast = "int" if width == 32 else "long"
        for start in range(0, len(values), len(INPUTS)):
            raw = choose([f"unchecked(({cast})0x{v:X}UL)" for v in values[start:start+5]])
            for mode in ("Direct", "Foreign", "Repeat"):
                name = f"{mode}_{kind}_{start}"
                target = f"PowerBridge.Test{kind}" if mode == "Foreign" else f"{kind}.IsPow2"
                value = f"({target}(a) ? 1 : 0)"
                if mode == "Repeat":
                    value = f"{value} + 2 * {value}"
                setup = f"var a = BitConverter.Int{width}BitsTo{kind}({raw});"
                methods.append(f"public static int {name}(int x) {{ {setup} return {value}; }}")
                writers.append(f"        Row(nameof({name}), {name});")
    caller = build(out / "caller", "PowerClient", "\n".join([*methods, ORACLE, *writers, "    }", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT + reference("PowerBridge", "bridge"))
    require(digest(caller.with_name(bridge.name)) == digest(bridge) != digest(wrong), "bridge identity")
    result = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, check=True, timeout=90)
    (out / "oracle.tsv").write_bytes(result.stdout)
    (out / "sites.tsv").write_bytes(result.stderr)
    return read_fixture(out)


def read_fixture(out):
    paths = [out / folder / "bin/Release/net10.0" / filename for folder, filename in
             (("caller", "PowerClient.dll"), ("bridge", "PowerBridge.dll"), ("wrong", "PowerBridge.dll"))]
    core, *metadata = (out / "sites.tsv").read_text(encoding="utf8").splitlines()
    require(digest(Path(core)) == CORE, "wrong CoreLib")
    sites, rows = defaultdict(list), {}
    for line in metadata:
        method, *fields = line.split("\t")
        sites[method].append(fields)
    for line in (out / "oracle.tsv").read_text(encoding="ascii").splitlines():
        owner, name, *values = line.split("\t")
        require(owner == "Entry" and name not in rows and len(values) == 5, "duplicate or incomplete result")
        rows[name] = list(map(int, values))
        limit = 3 if name.startswith("Repeat_") else 1
        require(set(rows[name]) <= {0, limit}, "unexpected Boolean result")
    wanted = {f"{mode}_{kind}_{start}" for kind in POWERS for start in range(0, 50, 5)
              for mode in ("Direct", "Foreign", "Repeat")}
    require(rows.keys() == wanted and sites.keys() == wanted | {"TestSingle", "TestDouble"}, "wrong inventory")
    return paths, rows, sites


def power_children(entry, kind, sample):
    """Exact child frames in CoreLib. The independent reference determines the result."""
    root, _, _, width = POWERS[kind]
    single = kind == "Single"

    def call(parent, site, token, name):
        return [entry, CORE, parent, site, token, CORE, token, "System." + name]

    _, _, method, token, _, _, spec = CASTS[kind + "Bits"]
    initial = call(root, "IL_0001", token, method.replace(".", "::"))
    events = [initial + ["enter"],
              [entry, CORE, token, "IL_0001", spec, CORE, "06008369",
               "System.Runtime.CompilerServices.Unsafe::BitCast", "service"],
              initial + ["return"]]
    if not 0 < sample < (1 << (width - 1)):
        return events

    for offset, definition, name in (
        (("IL_000E", "06001D91", "ExtractBiasedExponentFromBits"),
         ("IL_0015", "06001D92", "ExtractTrailingSignificandFromBits")) if single else
        (("IL_000F", "06001209", "ExtractBiasedExponentFromBits"),
         ("IL_0016", "0600120A", "ExtractTrailingSignificandFromBits"))
    ):
        child = call(root, offset, definition, kind + "::" + name)
        events.extend([child + ["enter"], child + ["return"]])
    if sample >= 1 << (23 if single else 52):
        return events

    # A positive denormal must take the software path. Require the actual
    # capability getter, the correct width and both internal PopCount frames.
    integer, bits = ("06002809", "06002CFD") if single else ("0600289A", "06002CFE")
    wrapper = call(root, "IL_001F" if single else "IL_0020", integer, f"UInt{width}::PopCount")
    inner = call(integer, "IL_0001", bits, "Numerics.BitOperations::PopCount")
    capability = call(bits, "IL_0000", "06007841" if single else "06007843",
                      "Runtime.Intrinsics.X86.Popcnt" + ("" if single else "+X64") + "::get_IsSupported")
    fallback = call(bits, "IL_0012" if single else "IL_0013", "06002D14" if single else "06002D15",
                    "Numerics.BitOperations::<PopCount>g__SoftwareFallback|" + ("22_0" if single else "23_0"))
    events.extend([wrapper + ["enter"], inner + ["enter"], capability + ["service"],
                   fallback + ["enter"], fallback + ["return"], inner + ["return"], wrapper + ["return"]])
    return events


def expected(selected, sites, images, route):
    dispatch, events = [], []
    if route == "reject":
        return dispatch, events
    for name in selected:
        entry = "Entry::" + name
        mode, kind, start = name.split("_")
        token, handler, signature, width = POWERS[kind]
        target = "System." + kind + "::IsPow2"
        calls = sites[name]
        require(len(calls) == (3 if mode == "Repeat" else 2), "incorrect call inventory")
        for sample in samples(width)[int(start):int(start)+5]:
            for i, outer in enumerate(calls):
                parent, il, raw, child, method, sig = outer
                dispatch.append([entry, il, "28", raw, entry, parent])
                if not i:
                    observer, definition, shape, code = OBSERVERS[kind[0]][0]
                    require((child, method, sig) == (definition, "System.BitConverter::" + observer, shape),
                            "wrong bit loader")
                    dispatch.append([entry, il, "100A3", code, entry, parent])
                    continue
                source, current, stack = images[0], outer, []
                if mode == "Foreign":
                    inner, = sites["Test" + kind]
                    require(outer[3:] == [inner[0], "PowerBridge::Test" + kind, signature], "wrong bridge")
                    stack.append([entry, source, *outer[:3], images[1], *outer[3:5]])
                    source, current = images[1], inner
                require(current[3:] == [token, target, signature], "wrong power predicate")
                if route == "legacy":
                    dispatch.append([entry, il, "100E5", handler, entry, parent])
                    continue
                dispatch.append([method, il, "20000", child, entry, parent])
                stack.append([entry, source, *current[:3], CORE, token, target])
                events.extend(row + ["enter"] for row in stack)
                events.extend(power_children(entry, kind, sample))
                events.extend(row + ["return"] for row in reversed(stack))
    return dispatch, events


def run(hosts, runtime, out, phase, dlls, rows, sites):
    caller, bridge, wrong = dlls
    fx = framework(runtime)
    inputs = [*dlls, *fx, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe",
              out / "oracle.tsv", out / "sites.tsv", Path(__file__), Path(float_steps.__file__)]
    hashes = {path: digest(path) for path in inputs}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    images = hashes[caller], hashes[bridge]
    direct = {k: values for k, values in rows.items() if not k.startswith("Foreign_")}
    foreign = {k: values for k, values in rows.items() if k.startswith("Foreign_")}
    full = "legacy" if phase == "baseline" else "managed"
    fallback = "reject" if phase == "removed" else "legacy"
    jobs = [
        ("direct", direct, fx, full),
        ("bridge", foreign, [bridge, *fx], "reject" if phase == "baseline" else "managed"),
        ("absent", direct, [], fallback),
        ("missing-core", direct, fx[:1], "legacy" if phase == "baseline" else "reject"),
        ("missing-facade", direct, fx[1:], fallback),
        ("missing-bridge", foreign, fx, "reject"),
        ("wrong-bridge", foreign, [wrong, *fx], "reject"),
        ("bridge-only", foreign, [bridge], "reject"),
        ("restored", direct, fx[::-1], full),
    ]
    for label, selected, dependencies, route in jobs:
        actual, dispatch, managed = invoke(hosts, out, label, dependencies, caller, selected)
        for name, values in selected.items():
            require([actual[name, x] for x in INPUTS] == answers(name, values, route), label + " wrong " + name)
        wanted, frames = expected(selected, sites, images, route)
        events = [s.split("\t") for s in managed.read_text(encoding="utf8").splitlines()]
        require(dispatch == wanted, label + " wrong secondary dispatch")
        require(events == frames, label + " wrong managed frames")
        print("PASS", phase, label, route, len(actual), "rows", len(dispatch), "dispatch", len(events), "events",
              sum(e[-2].endswith("::get_IsSupported") for e in events), "capabilities", flush=True)
    require(all(digest(path) == value for path, value in hashes.items()), "changed input")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--phase", choices=("baseline", "prefer", "removed"), required=True)
    args = parser.parse_args()
    args.out = args.out.resolve()
    args.out.mkdir(parents=True)
    run(args.hosts, args.runtime, args.out, args.phase, *prepare(args.out))
