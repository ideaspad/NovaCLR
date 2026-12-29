"""Verify floating-point predicate migration against .NET 10.0.14 and both NovaCLR hosts.

Run classification_cases.py --hosts HOSTS --runtime FX --out NEW [--phase removed] [--recovery EXE].
The phase controls assertions only. Each phase uses its own build of both hosts.
For same-handle checks, link classification_recovery.c against the same removed-phase
novaclr.lib and supply that executable with --recovery.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from float_bits import INFINITY, check_patterns
from float_cases import ORACLE
from math_cases import cast, choose
from migration import require
from observer_cases import PATTERNS
from scalar_cases import framework, reference
from signed_cases import SETUP, batches


# Single and Double MethodDefs in the locked 10.0.14 implementation and old MathScalar op.
PREDICATES = {
    "IsFinite": ("06001D93", "0600120B", "37"),
    "IsInfinity": ("06001D94", "0600120C", "38"),
    "IsPositive": ("06001E26", "0600129E", "3E"),
    "IsPositiveInfinity": ("06001D9A", "06001212", "3F"),
    "IsNegativeInfinity": ("06001D98", "06001210", "40"),
    "IsNormal": ("06001D99", "06001211", "41"),
    "IsSubnormal": ("06001D9B", "06001213", "42"),
    "IsRealNumber": ("06001E27", "0600129F", "43"),
}
KINDS = {"Single": (32, "int", "0C"), "Double": (64, "long", "0D")}


def classify(width, bits, op):
    sign = 1 << (width - 1)
    magnitude = bits & (sign - 1)
    inf = INFINITY[width]
    minimum = sign - inf
    return int({
        "IsFinite": magnitude < inf,
        "IsInfinity": magnitude == inf,
        "IsPositive": bits < sign,
        "IsPositiveInfinity": bits == inf,
        "IsNegativeInfinity": bits == sign + inf,
        "IsNormal": minimum <= magnitude < inf,
        "IsSubnormal": 0 < magnitude < minimum,
        "IsRealNumber": magnitude <= inf,
    }[op])


def prepare(out):
    wrappers, wrong, methods, checks = [], [], [], []
    expected, targets = {}, {}
    for index, (kind, (width, integer, tag)) in enumerate(KINDS.items()):
        samples = PATTERNS[width]
        check_patterns(width, samples, 25)
        for op, tokens in PREDICATES.items():
            key = f"{kind}_{op}"
            api = kind + "." + op
            targets[key] = [tokens[index], "System." + kind + "::" + op, "000102" + tag]
            wrappers.append(f"public static bool {key}({kind} value) => {api}(value);")
            wrong.append(f"public static bool {key}({integer} value) => value != 0;")
            checks.append(f'        Sites(typeof(PredicateBridge), "{key}");')
            for start in range(0, len(samples), len(INPUTS)):
                bits = samples[start:start + len(INPUTS)]
                raw = choose([cast(integer, f"0x{n:X}UL") for n in bits])
                for mode in ("Direct", "Foreign", "Repeat", "Offset"):
                    name = f"{mode}_{key}_{start}"
                    call = "PredicateBridge." + key if mode == "Foreign" else api
                    setup = f"var f = BitConverter.Int{width}BitsTo{kind}({raw});"
                    if mode == "Offset":
                        size = width // 8
                        setup = f"byte[] b = BitConverter.GetBytes({raw}); var a = new byte[{size + 1}]; "
                        setup += " ".join(f"a[{i+1}] = b[{i}];" for i in range(size))
                        setup += f" {kind} f = BitConverter.To{kind}(a, 1);"
                    value = f"({call}(f) ? 1 : 0)"
                    if mode == "Repeat":
                        value = f"{value} + 2 * {value}"
                    methods.append(f"public static int {name}(int x) {{ {setup} return {value}; }}")
                    checks.append(f"        Row(nameof({name}), {name});")
                    factor = 3 if mode == "Repeat" else 1
                    expected[name] = [factor * classify(width, n, op) for n in bits]

    def library(folder, source):
        body = "\n".join(["using System;", "public static class PredicateBridge {", *source, "}"])
        return build(out / folder, "PredicateBridge", body, PROJECT)

    bridge = library("bridge", wrappers)
    mismatch = library("wrong", wrong)
    code = "\n".join(["using System;", "public static class Entry {", *methods, ORACLE, *checks, "    }", "}"])
    project = "<OutputType>Exe</OutputType>" + PROJECT + reference("PredicateBridge", "bridge")
    caller = build(out / "caller", "PredicateClient", code, project)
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
    require([r[:2] for r in lines] == [["Entry", n] for n in expected] and len(lines) == 320, "oracle inventory")
    rows = {r[1]: list(map(int, r[2:])) for r in lines}
    require(rows == expected, "reference disagrees with raw bit classification")
    require(set(sites) == set(targets) | set(rows), "site inventory")
    for key, signature in targets.items():
        inner, = sites[key]
        require(inner[3:] == signature, "wrong inner target " + key)
    for name in rows:
        mode, kind, op, _ = name.split("_")
        key, tag = kind + "_" + op, kind[0]
        inputs = ["Bytes" + tag, "Read" + tag] if mode == "Offset" else ["Input" + tag]
        target = targets[key]
        if mode == "Foreign":
            target = [sites[key][0][0], "PredicateBridge::" + key, target[2]]
        calls = [list(SETUP[k][:3]) for k in inputs] + [target] * (2 if mode == "Repeat" else 1)
        require([c[3:] for c in sites[name]] == calls, "wrong caller signature " + name)
    return caller, bridge, mismatch, rows, sites

def children(entry, root, kind, op):
    """Require each nested CoreLib IL frame and each closed BitCast service separately."""
    events = []
    single = kind == "Single"
    width = KINDS[kind][0]

    def frame(parent, il, token, name):
        return [entry, CORE, parent, il, token, CORE, token, "System." + name]

    def bits(parent, il, reverse=False, signed=False):
        if signed:
            target = ("06000D4B", "2B000237") if single else ("06000D49", "2B000235")
            name = f"{kind}ToInt{width}Bits"
        elif reverse:
            target = ("06000D52", "2B00023C") if single else ("06000D50", "2B00023A")
            name = f"UInt{width}BitsTo{kind}"
        else:
            target = ("06000D51", "2B00023B") if single else ("06000D4F", "2B000239")
            name = f"{kind}ToUInt{width}Bits"
        token, spec = target
        call = frame(parent, il, token, "BitConverter::" + name)
        events.append(call + ["enter"])
        events.append([entry, CORE, token, "IL_0001", spec, CORE, "06008369",
                       "System.Runtime.CompilerServices.Unsafe::BitCast", "service"])
        events.append(call + ["return"])

    if op in ("IsInfinity", "IsNormal", "IsSubnormal"):
        chain = [("06001E1C", "Single"), ("060006B6", "MathF"), ("06000638", "Math")] if single else [
            ("06001294", "Double"), ("06000637", "Math")]
        parent = root
        frames = []
        for token, owner in chain:
            frames.append(frame(parent, "IL_0001", token, owner + "::Abs"))
            parent = token
        events.extend(f + ["enter"] for f in frames)
        bits(parent, "IL_0001")
        bits(parent, "IL_000C" if single else "IL_0010", reverse=True)
        events.extend(f + ["return"] for f in reversed(frames))
        bits(root, "IL_0006")
    elif op in ("IsFinite", "IsPositive"):
        bits(root, "IL_0001", signed=op == "IsPositive")
    return events


def witness(name, route, sites, client, library):
    dispatch, events = [], []
    if route == "reject":
        return dispatch, events
    mode, kind, op, _ = name.split("_")
    entry = "Entry::" + name
    setup = ["Bytes" + kind[0], "Read" + kind[0]] if mode == "Offset" else ["Input" + kind[0]]
    for i, (method, il, raw, token, owner, _) in enumerate(sites[name]):
        dispatch.append([entry, il, "28", raw, entry, method])
        if i < len(setup):
            dispatch.append([entry, il, "100A3", f"{SETUP[setup[i]][3]:08X}", entry, method])
            continue
        if route == "legacy":
            code = "0000" + PREDICATES[op][2] + KINDS[kind][2]
            dispatch.append([entry, il, "100E5", code, entry, method])
            continue
        dispatch.append([owner, il, "20000", token, entry, method])
        foreign = mode == "Foreign"
        frames = [[entry, client, method, il, raw, library if foreign else CORE, token, owner]]
        if foreign:
            inner, = sites[kind + "_" + op]
            frames.append([entry, library, *inner[:3], CORE, *inner[3:5]])
        events.extend(f + ["enter"] for f in frames)
        events.extend(children(entry, frames[-1][6], kind, op))
        events.extend(f + ["return"] for f in reversed(frames))
    return dispatch * len(INPUTS), events * len(INPUTS)


def check_recovery(host, out, caller, fx, bridge, mismatch, rows, sites):
    # Each entry's final call is the predicate or its external wrapper. Use
    # only those one-call variants for the diagnostic and Boolean ABI checks.
    records = []
    for mode in ("Direct", "Foreign"):
        group = [name for name in rows if name.startswith(mode + "_")]
        require(len(group) == 80, "incomplete recovery group " + mode)
        for name in group:
            method, il = sites[name][-1][:2]
            records.extend((name, method, il, "".join(map(str, rows[name]))))
    proc = subprocess.run([host, caller, *fx, bridge, mismatch, *records],
                          cwd=out, capture_output=True, timeout=480)
    (out / "recovery.log").write_bytes(proc.stdout + proc.stderr)
    # Ten successful and fifteen rejected groups. Each group contains
    # 80 method handles, each tested with five singles and one in-place batch.
    expected = b"PASS predicates accepted_calls=4800 rejected_calls=7200 stale_handles=480"
    require(proc.returncode == 0 and proc.stdout.splitlines()[-1:] == [expected],
            "same-handle recovery failed, see recovery.log")
    print(expected.decode("ascii"), flush=True)


def verify(hosts, runtime, out, phase, recovery=None):
    fx = framework(runtime)
    require(recovery is None or phase == "removed", "same-handle checks require removed bindings")
    out.mkdir(parents=True)
    caller, bridge, mismatch, rows, sites = prepare(out)
    paths = [hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", *fx, caller, bridge, mismatch,
             out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    if recovery:
        paths.append(recovery)
    hashes = {p: digest(p) for p in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    summary = ["phase\tgroup\tpassed\tstatus5\tdispatch_rows\tmanaged_events\tbitcast_services"]
    for label, selected, images, route in batches(rows, phase, fx, bridge, mismatch):
        actual, dispatch, managed = invoke(hosts, out, label, images, caller, selected)
        events = [line.split("\t") for line in managed.read_text(encoding="ascii").splitlines()]
        expected_dispatch, expected_events = [], []
        passed = refused = 0
        for name, values in selected.items():
            mode = "reject" if label == "mismatch" and name.startswith("Foreign_") else route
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
        require(events == expected_events, label + " incorrect image, nested path, service or return")
        services = sum(e[-1] == "service" for e in events)
        summary.append("\t".join(map(str, (phase, label, passed, refused, len(dispatch), len(events), services))))
        print("PASS", summary[-1], flush=True)
    if recovery:
        check_recovery(recovery, out, caller, fx, bridge, mismatch, rows, sites)
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--phase", choices=("baseline", "prefer", "removed"), default="removed")
    parser.add_argument("--recovery", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.phase,
           args.recovery.resolve() if args.recovery else None)


