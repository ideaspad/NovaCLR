"""TASK-054, signed conversion and sign-bit checks on Windows x64, .NET 10.0.14.

python -B tests/compat/bcl_audit/signed_cases.py --hosts HOSTS --runtime FX --out NEW --phase removed
Run each phase on its own real pair of hosts. The phase selects assertions, never execution.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from float_bits import check_patterns
from float_cases import ORACLE
from math_cases import cast, choose
from migration import require
from observer_cases import PATTERNS, site
from scalar_cases import framework, reference


# C# input and output, target, actual 10.0.14 MethodDef, signature and old operation.
SIGNED = {
    "NegativeS": ("float", "bool", "Single.IsNegative", "06001D97", "0001020C", "3D0C"),
    "NegativeD": ("double", "bool", "Double.IsNegative", "0600120F", "0001020D", "3D0D"),
    "BitsS": ("float", "int", "BitConverter.SingleToInt32Bits", "06000D4B", "0001080C", "38"),
    "BitsD": ("double", "long", "BitConverter.DoubleToInt64Bits", "06000D49", "00010A0D", "3A"),
}
BITCAST = {"S": "2B000237", "D": "2B000235"}
# Reverse signed overloads survive; only input construction may use them.
SETUP = {
    "InputS": ("06000D4C", "System.BitConverter::Int32BitsToSingle", "00010C08", 0x3C),
    "InputD": ("06000D4A", "System.BitConverter::Int64BitsToDouble", "00010D0A", 0x3D),
    "BytesS": site(8, False), "BytesD": site(10, False),
    "ReadS": site(12, True), "ReadD": site(13, True),
}
# The replacements have the same image identity, public method names and argument widths.
# Change only argument kind for IsNegative, only return signedness for the bit conversions.
MISMATCH = """public static class SignedBridge {
    public static bool NegativeS(int x) => true;
    public static bool NegativeD(long x) => true;
    public static uint BitsS(float x) => 17u;
    public static ulong BitsD(double x) => 19ul;
}"""


def int32(bits):
    return (bits + (1 << 31)) % (1 << 32) - (1 << 31)


def entries():
    for key, (kind, result, api, *_) in SIGNED.items():
        tag = key[-1]
        width = 32 if tag == "S" else 64
        integer = "int" if tag == "S" else "long"
        words = 1 if result == "bool" else width // 32
        patterns = PATTERNS[width]
        check_patterns(width, patterns, 25)
        for first in range(0, len(patterns), 5):
            samples = patterns[first:first+5]
            raw = choose([cast(integer, f"0x{n:X}UL") for n in samples])
            for mode in ("Direct", "Foreign", "Repeat", "Offset"):
                call = "SignedBridge." + key if mode == "Foreign" else api
                setup = f"var f = BitConverter.Int{width}BitsTo{'Single' if tag == 'S' else 'Double'}({raw});"
                order = ["Input" + tag, key]
                if mode == "Offset":
                    size = width // 8
                    setup = f"byte[] b = BitConverter.GetBytes({raw}); var a = new byte[{size + 1}]; "
                    setup += " ".join(f"a[{i+1}] = b[{i}];" for i in range(size))
                    setup += f" {kind} f = BitConverter.To{'Single' if tag == 'S' else 'Double'}(a, 1);"
                    order = ["Bytes" + tag, "Read" + tag, key]
                if mode == "Repeat":
                    order.append(key)
                for word in range(words):
                    name = f"{mode}_{key}_{first//5}_{word}"
                    if result == "bool":
                        value = f"({call}(f) ? 1 : 0)"
                        expected = [n >> (width - 1) for n in samples]
                    else:
                        value = cast("int", f"{call}(f)" + (" >> 32" if word else ""))
                        expected = [int32(n >> (word * 32)) for n in samples]
                    if mode == "Repeat":
                        # An odd multiplier preserves all 32 output bits modulo 2^32.
                        value = f"unchecked({value} + 2 * {value})"
                        expected = [int32(3 * n) for n in expected]
                    yield name, order, setup + f" return {value};", expected


def prepare(out):
    wrappers, code, checks = [], [], []
    for key, (kind, result, api, *_) in SIGNED.items():
        wrappers.append(f"public static {result} {key}({kind} value) => {api}(value);")
        checks.append(f'        Sites(typeof(SignedBridge), "{key}");')
    body = "\n".join(["using System;", "public static class SignedBridge {", *wrappers, "}"])
    bridge = build(out / "bridge", "SignedBridge", body, PROJECT)
    mismatch = build(out / "mismatch", "SignedBridge", MISMATCH, PROJECT)
    order, expected = {}, {}
    for name, calls, statements, values in entries():
        code.append(f"    public static int {name}(int x) {{ {statements} }}")
        checks.append(f"        Row(nameof({name}), {name});")
        order[name], expected[name] = calls, values
    source = "\n".join(["using System;", "public static class Entry {", *code, ORACLE, *checks, "    }", "}"])
    project = "<OutputType>Exe</OutputType>" + PROJECT + reference("SignedBridge", "bridge")
    caller = build(out / "caller", "SignedClient", source, project)
    require(digest(caller.with_name(bridge.name)) == digest(bridge) != digest(mismatch), "bridge identity")
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          cwd=out, capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "oracle.log").write_bytes(proc.stderr)
    require(proc.returncode == 0, "reference failure")
    core_path, *metadata = proc.stderr.decode("utf8").splitlines()
    require(digest(Path(core_path)) == CORE, "oracle CoreLib drift")
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    sites = defaultdict(list)
    for line in metadata:
        name, *fields = line.split("\t")
        sites[name].append(fields)
    lines = [s.split("\t") for s in proc.stdout.decode("ascii").splitlines()]
    require([r[:2] for r in lines] == [["Entry", n] for n in order] and len(order) == 100, "oracle inventory")
    rows = {r[1]: list(map(int, r[2:])) for r in lines}
    for name in order:
        require(rows[name] == expected[name], f".NET disagrees with raw bits {name} {rows[name]} {expected[name]}")
    return caller, bridge, mismatch, order, rows, sites


def check_sites(order, sites):
    require(set(sites) == set(SIGNED) | set(order), "site inventory")
    for name, calls in {**order, **{key: [key] for key in SIGNED}}.items():
        for key, call in zip(calls, sites[name], strict=True):
            if key in SETUP:
                token, owner, sig, _ = SETUP[key]
            else:
                _, _, api, token, sig, _ = SIGNED[key]
                owner = "System." + api.replace(".", "::")
                if name.startswith("Foreign_"):
                    token, owner = sites[key][0][0], "SignedBridge::" + key
            require(call[3:] == [token, owner, sig], "wrong call target " + name)
            require(call[0].startswith("06") and call[2].startswith("0A"), "wrong token kind " + name)


def witness(name, calls, sites, client, library, route):
    """Derive the exact dispatch and enter/service/return receipts for one wrapper."""
    entry = "Entry::" + name
    dispatch, events = [], []
    if route == "reject":
        return dispatch, events
    for key, row in zip(calls, sites[name], strict=True):
        method, il, raw, token, owner, _ = row
        dispatch.append([entry, il, "28", raw, entry, method])
        if key in SETUP or route == "legacy":
            code = f"{SETUP[key][3]:08X}" if key in SETUP else SIGNED[key][5].zfill(8)
            native = "100E5" if key.startswith("Negative") else "100A3"
            dispatch.append([entry, il, native, code, entry, method])
            continue
        dispatch.append([owner, il, "20000", token, entry, method])
        foreign = name.startswith("Foreign_")
        frames = [[entry, client, method, il, raw, library if foreign else CORE, token, owner]]
        if foreign:
            inner, = sites[key]
            frames.append([entry, library, *inner[:3], CORE, *inner[3:5]])
        # The sign test calls the same signed conversion before comparing to zero.
        tag = key[-1]
        _, _, api, bits, _, _ = SIGNED["Bits" + tag]
        if key.startswith("Negative"):
            frames.append([entry, CORE, SIGNED[key][3], "IL_0001", bits, CORE, bits,
                           "System." + api.replace(".", "::")])
        events.extend(f + ["enter"] for f in frames)
        events.append([entry, CORE, bits, "IL_0001", BITCAST[tag], CORE, "06008369",
                       "System.Runtime.CompilerServices.Unsafe::BitCast", "service"])
        events.extend(f + ["return"] for f in reversed(frames))
    return dispatch * len(INPUTS), events * len(INPUTS)


def batches(rows, phase, fx, bridge, mismatch):
    def select(prefix):
        return {k: v for k, v in rows.items() if k.startswith(prefix + "_")}

    direct, foreign = select("Direct"), select("Foreign")
    route = "legacy" if phase == "baseline" else "managed"
    via = "reject" if phase == "baseline" else "managed"
    yield "direct", direct, fx, route
    yield "repeat", select("Repeat"), fx, route
    yield "offset", select("Offset"), fx, route
    yield "foreign", foreign, [bridge, *fx], via
    # In the prefer build a present facade selects the IL path. Once selected,
    # missing CoreLib is an error even while the old direct binding still exists.
    without_facade = "reject" if phase == "removed" else "legacy"
    yield "absent", direct, [], without_facade
    yield "no-core", direct, fx[:1], "legacy" if phase == "baseline" else "reject"
    yield "no-facade", direct, fx[1:], without_facade
    yield "no-bridge", foreign, fx, "reject"
    yield "bridge-only", foreign, [bridge], "reject"
    yield "mismatch", {**foreign, **direct}, [mismatch, *fx], route
    yield "restored", foreign, [*fx[::-1], bridge], via


def check_group(out, label, phase, selected, route, actual, dispatch, events, order, sites, client, library):
    reasons = {
        "absent": "unbound external method", "no-facade": "unbound external method",
        "no-core": "assembly: missing identity", "no-bridge": "unbound external method",
        "bridge-only": "unsupported nested call" if phase == "baseline" else "assembly: missing identity",
        "mismatch": "missing managed method signature", "foreign": "unsupported nested call",
        "restored": "unsupported nested call",
    }
    raw, expected, diagnostics = [], [], []
    passed, refused = 0, 0
    for name, values in selected.items():
        mode = "reject" if label == "mismatch" and name.startswith("Foreign_") else route
        calls = order[name]
        want = answers(name, values, mode)
        for x, pair in zip(INPUTS, want, strict=True):
            require(actual[name, x] == pair, f"{label} {name} {x} expected {pair}, got {actual[name,x]}")
        if mode == "reject":
            caller, il = sites[name][-1][:2]
            diagnostic = f"  invoke: 0x{caller} {il}: {reasons[label]} [SignedClient.dll!Entry.{name}]"
            diagnostics.extend([diagnostic] * len(INPUTS))
            refused += len(INPUTS)
        else:
            passed += len(INPUTS)
        pairs, frames = witness(name, calls, sites, client, library, mode)
        raw.extend(pairs)
        expected.extend(frames)
    log = (out / (label + ".priority_plain.log")).read_text(encoding="utf8")
    require([line for line in log.splitlines() if "invoke:" in line] == diagnostics, label + " wrong rejection site")
    require(dispatch == raw, label + " unexpected method, site or native operation")
    require(events == expected, label + " incorrect frame, image, signed BitCast or return")
    return passed, refused, len(dispatch), len(events), sum(row[-1] == "service" for row in events)


def verify(hosts, runtime, out, phase):
    fx = framework(runtime)
    out.mkdir(parents=True)
    caller, bridge, mismatch, order, rows, sites = prepare(out)
    check_sites(order, sites)
    inputs = [hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", *fx, caller, bridge, mismatch,
              out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    hashes = {p: digest(p) for p in inputs}
    manifest = [h + "  " + (p.relative_to(out).as_posix() if p.is_relative_to(out) else p.name)
                for p, h in hashes.items()]
    (out / "inputs.sha256").write_text("\n".join(manifest) + "\n", encoding="ascii")
    summary = ["phase\tgroup\tpassed\tstatus5\tdispatch_rows\tmanaged_events\tbitcast_services"]
    for label, selected, images, route in batches(rows, phase, fx, bridge, mismatch):
        actual, dispatch, managed = invoke(hosts, out, label, images, caller, selected)
        events = [line.split("\t") for line in managed.read_text(encoding="ascii").splitlines()]
        counts = check_group(out, label, phase, selected, route, actual, dispatch, events, order, sites,
                             hashes[caller], hashes[bridge])
        summary.append("\t".join(map(str, (phase, label, *counts))))
        print("PASS", summary[-1], flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "execution inputs changed")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--phase", choices=("baseline", "prefer", "removed"), default="removed")
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.phase)

