"""Check the five floating-point Sign overloads with .NET 10.0.14 x64 as oracle.

Run python -B tests/compat/bcl_audit/float_signs.py --hosts HOSTS --runtime FX
--phase baseline|prefer|removed --out FRESH. Requires the .NET 10 SDK and the
ordinary and audit NovaCLR hosts. Every mismatch exits nonzero.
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
from minmax_cases import OBSERVERS
from observer_cases import PATTERNS
from scalar_cases import framework, reference


# Pinned MethodDefs, not the MemberRefs of either generated assembly.
SIGN = {
    "Single": ("Single", "Single", "06001E18"),
    "Double": ("Double", "Double", "06001290"),
    "MathF": ("MathF", "Single", "060006C7"),
    "MathS": ("Math", "Single", "06000690"),
    "MathD": ("Math", "Double", "0600068A"),
}


def cases():
    for key, (owner, kind, _) in SIGN.items():
        width = 32 if kind == "Single" else 64
        cast = "int" if width == 32 else "long"
        for start in range(0, len(PATTERNS[width]), len(INPUTS)):
            bits = PATTERNS[width][start:start + len(INPUTS)]
            raw = choose([f"unchecked(({cast})0x{b:X}UL)" for b in bits])
            for mode in ("Direct", "Foreign", "Repeat"):
                name = f"{mode}_{key}_{start}"
                target = "SignBridge." + key if mode == "Foreign" else owner + ".Sign"
                result = f"{target}(a)"
                if mode == "Repeat":
                    result += f" + 2 * {target}(a)"
                yield name, f"""public static int {name}(int x) {{
    var a = BitConverter.Int{width}BitsTo{kind}({raw});
    try {{ return {result}; }}
    catch (OverflowException) {{ return -29; }}
    catch (ArithmeticException) {{ return 17; }}
}}"""


def prepare(folder):
    writers = []
    def bridge(wrong):
        code = ["using System;", "public static class SignBridge {"]
        for key, (owner, kind, _) in SIGN.items():
            arg = ("int" if kind == "Single" else "long") if wrong else kind
            result = "(int)a" if wrong else "System." + owner + ".Sign(a)"
            code.append(f"public static int {key}({arg} a) => {result};")
            if not wrong:
                writers.append(f'        Sites(typeof(SignBridge), "{key}");')
        return build(folder / ("wrong" if wrong else "bridge"), "SignBridge", "\n".join([*code, "}"]), PROJECT)

    expected = bridge(False)
    mismatch = bridge(True)
    methods = ["using System;", "public static class Entry {"]
    for name, body in cases():
        methods.append(body)
        writers.append(f"        Row(nameof({name}), {name});")
    caller = build(folder / "caller", "SignClient", "\n".join([*methods, ORACLE, *writers, "    }", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT + reference("SignBridge", "bridge"))
    require(digest(caller.with_name(expected.name)) == digest(expected) != digest(mismatch), "bridge assembly")
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, check=True, timeout=90)
    (folder / "oracle.tsv").write_bytes(proc.stdout)
    (folder / "sites.tsv").write_bytes(proc.stderr)
    return read_fixture(folder)


def read_fixture(folder):
    paths = [folder / side / "bin/Release/net10.0" / image for side, image in
             (("caller", "SignClient.dll"), ("bridge", "SignBridge.dll"), ("wrong", "SignBridge.dll"))]
    core, *metadata = (folder / "sites.tsv").read_text(encoding="utf8").splitlines()
    require(digest(Path(core)) == CORE, "wrong runtime image")
    sites, rows = defaultdict(list), {}
    for line in metadata:
        name, *fields = line.split("\t")
        require(len(fields) == 6, "invalid site data")
        sites[name].append(fields)
    for line in (folder / "oracle.tsv").read_text(encoding="ascii").splitlines():
        owner, name, *fields = line.split("\t")
        require(owner == "Entry" and name not in rows and len(fields) == len(INPUTS), "wrong reference row")
        rows[name] = list(map(int, fields))
        limit = 3 if name.startswith("Repeat_") else 1
        require(set(rows[name]) <= {-limit, 0, limit, 17}, "unexpected Sign result")
    wanted = {key for key, _ in cases()}
    require(rows.keys() == wanted and sites.keys() == wanted | SIGN.keys(), "wrong Sign inventory")
    return paths, rows, sites


def shape(key):
    owner, kind, token = SIGN[key]
    width = 32 if kind == "Single" else 64
    tag = "0C" if width == 32 else "0D"
    return kind, width, token, "System." + owner + "::Sign", "000108" + tag, "000001" + tag


def forwarded(key):
    """Every edge from the public overload to the actual comparison method."""
    if key == "Single":
        return ("MathF", "MathS")
    return {"MathF": ("MathS",), "Double": ("MathD",)}.get(key, ())


def core_events(entry, key, nan):
    """Model the pinned forwarding frames and the original arithmetic failure path."""
    _, width, parent, _, _, _ = shape(key)
    stack = []
    for hop in forwarded(key):
        _, _, child, target, _, _ = shape(hop)
        link = [entry, CORE, parent, "IL_0001", child, CORE, child, target]
        yield link + ["enter"]
        stack.append(link)
        parent = child
    if nan:
        # Math.Sign has three comparison blocks, ten bytes each for Single
        # and fourteen bytes each for Double, then the resource/throw path.
        start = 30 if width == 32 else 42
        resource = [entry, CORE, parent, f"IL_{start:04X}", "06002182", CORE,
                    "06002182", "System.SR::get_Arithmetic_NaN"]
        yield resource + ["enter"]
        yield [entry, CORE, "06002182", "IL_0005", "06001F56", CORE, "06001F56",
               "System.SR::GetResourceString", "service"]
        yield resource + ["return"]
        yield [entry, CORE, parent, f"IL_{start + 5:04X}", "06000CBA", CORE, "06000CBA",
               "System.ArithmeticException::.ctor", "service"]
        yield [entry, CORE, parent, f"IL_{start + 10:04X}", "00000000", CORE, parent,
               "System.Math::Sign", "throw"]
    for link in reversed(stack):
        yield link + ["unwind" if nan else "return"]


def expected(selected, sites, images, route):
    dispatch, events = [], []
    if route == "reject":
        return dispatch, events
    for name in selected:
        entry = "Entry::" + name
        mode, key, start = name.split("_")
        kind, width, token, target, signature, handler = shape(key)
        calls = sites[name]
        require(len(calls) == (3 if mode == "Repeat" else 2), "unexpected Sign call count")
        sign = 1 << (width - 1)
        infinity = 0x7F800000 if width == 32 else 0x7FF0000000000000
        for sample in PATTERNS[width][int(start):int(start) + len(INPUTS)]:
            nan = (sample & (sign - 1)) > infinity
            # The first call throws before the second can execute.
            for i, outer in enumerate(calls[:2] if nan else calls):
                caller, site, raw, child, method, sig = outer
                dispatch.append([entry, site, "28", raw, entry, caller])
                if not i:
                    observer, definition, blob, code = OBSERVERS[kind[0]][0]
                    require((child, method, sig) == (definition, "System.BitConverter::" + observer, blob),
                            "wrong Sign operand loader")
                    dispatch.append([entry, site, "100A3", code, entry, caller])
                    continue
                source, current, stack = images[0], outer, []
                if mode == "Foreign":
                    inner, = sites[key]
                    require(outer[3:] == [inner[0], "SignBridge::" + key, signature], "wrong Sign bridge")
                    stack.append([entry, source, *outer[:3], images[1], *outer[3:5]])
                    source, current = images[1], inner
                require(current[3:] == [token, target, signature], "wrong Sign overload")
                if route == "legacy":
                    dispatch.append([entry, site, "100E5", handler, entry, caller])
                    continue
                dispatch.append([method, site, "20001" if nan else "20000", child, entry, caller])
                stack.append([entry, source, *current[:3], CORE, token, target])
                events.extend(link + ["enter"] for link in stack)
                events.extend(core_events(entry, key, nan))
                events.extend(link + ["unwind" if nan else "return"] for link in reversed(stack))
    return dispatch, events


def run(hosts, runtime, fixture, out, phase):
    dlls, rows, sites = read_fixture(fixture)
    caller, bridge, wrong = dlls
    fx = framework(runtime)
    inputs = [*dlls, *fx, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe",
              fixture / "oracle.tsv", fixture / "sites.tsv", Path(__file__)]
    hashes = {p: digest(p) for p in inputs}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    images = hashes[caller], hashes[bridge]
    direct = {k: v for k, v in rows.items() if not k.startswith("Foreign_")}
    foreign = {k: v for k, v in rows.items() if k.startswith("Foreign_")}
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
        require(dispatch == wanted, label + " wrong Sign dispatch")
        require(events == frames, label + " wrong Sign event stream")
        print("PASS", phase, label, route, len(actual), "rows", len(dispatch), "dispatch", len(events),
              "events", sum(e[-1] == "throw" for e in events), "throws", flush=True)
    require(all(digest(p) == old for p, old in hashes.items()), "Sign input changed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("hosts", "runtime", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--phase", choices=("baseline", "prefer", "removed"), required=True)
    args = parser.parse_args()
    args.out = args.out.resolve()
    args.out.mkdir(parents=True)
    prepare(args.out)
    run(args.hosts, args.runtime, args.out, args.out, args.phase)
