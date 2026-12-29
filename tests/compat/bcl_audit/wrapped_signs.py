"""Exercise Half.Sign and NFloat.Sign with exact operand bits and real CoreLib bodies.

Run in the checkout root with --baseline OLD [--prefer DUAL] --removed NEW --runtime FX
--out FRESH. Uses both hosts and an independent version-locked Microsoft oracle.
Ordinary dependencies and a separate optional facade group are checked independently.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, digest, invoke
from external_cases import build
from float_cases import ORACLE
from math_cases import choose
from migration import require
from priority_wrapped_signs import INTEROP, WRAPPERS, wrapped_events
from scalar_cases import framework


BITS = {
    "Half": (0, 0x8000, 0x7C00, 0xFC00, 1, 0x8001, 0x03FF, 0x0400, 0x7BFF, 0xFBFF,
             0x7E00, 0xFE12, 0x7C01, 0xFC01, 0xFFFF, 0x3C00, 0xBC00, 0xBC01, 0x3555, 0xB555),
    "NFloat": (0, 0x8000000000000000, 0x7FF0000000000000, 0xFFF0000000000000, 1,
               0x8000000000000001, 0x000FFFFFFFFFFFFF, 0x0010000000000000, 0x7FEFFFFFFFFFFFFF,
               0xFFEFFFFFFFFFFFFF, 0x7FF8000000000000, 0xFFF800007FFFFFED, 0x7FF0000000000001,
               0xFFF0000000000001, 0xFFFFFFFFFFFFFFFF, 0x3FF0000000000000, 0xBFF0000000000000,
               0xBFF0000000000001, 0x3FD5555555555555, 0xBFD5555555555555),
}


def samples():
    for kind, values in BITS.items():
        for start in range(0, len(values), len(INPUTS)):
            args = values[start:start + len(INPUTS)]
            for repeat in (1, 2):
                yield f"{kind}_{start}_{repeat}", kind, args, repeat


def prepare(out):
    methods = ["using System;", "using System.Runtime.InteropServices;", "public static class Entry {"]
    writers = []
    for name, kind, args, repeat in samples():
        literals = choose([f"0x{x:X}UL" for x in args])
        value = (f"BitConverter.UInt16BitsToHalf((ushort)({literals}))" if kind == "Half" else
                 f"(NFloat)BitConverter.Int64BitsToDouble(unchecked((long)({literals})))")
        call = f"{kind}.Sign(a)" + (f" + 2 * {kind}.Sign(a)" if repeat == 2 else "")
        methods.append(f"""public static int {name}(int x) {{
    var a = {value};
    try {{ return {call}; }}
    catch (OverflowException) {{ return -29; }}
    catch (ArithmeticException) {{ return 17; }}
}}""")
        writers.append(f"        Row(nameof({name}), {name});")
    dll = build(out / "caller", "WrappedSigns", "\n".join([*methods, ORACLE, *writers, "    }", "}"]),
                "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                          check=True, capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)


LOADERS = {
    "06000D54": ("System.BitConverter::UInt16BitsToHalf", "100A3", "0000003E"),
    "06000D4A": ("System.BitConverter::Int64BitsToDouble", "100A3", "0000003D"),
    "06007D5E": ("System.Runtime.InteropServices.NFloat::op_Explicit", "100E5", "00007884"),
}


def classes(kind, bits):
    sign, infinity = (0x8000, 0x7C00) if kind == "Half" else (1 << 63, 0x7FF0000000000000)
    magnitude = bits & (sign - 1)
    return magnitude > infinity, not magnitude


def read_fixture(folder):
    dll = folder / "caller/bin/Release/net10.0/WrappedSigns.dll"
    core, *records = (folder / "sites.tsv").read_text(encoding="utf8").splitlines()
    require(digest(Path(core)) == CORE, "wrong reference CoreLib")
    sites = defaultdict(list)
    for line in records:
        name, *fields = line.split("\t")
        require(len(fields) == 6, "invalid physical site")
        sites[name].append(fields)
    rows = {}
    for line in (folder / "oracle.tsv").read_text(encoding="utf8").splitlines():
        owner, name, *values = line.split("\t")
        require(owner == "Entry" and name not in rows and len(values) == len(INPUTS), "wrong oracle row")
        rows[name] = list(map(int, values))
    require(list(rows) == list(sites) == [name for name, *_ in samples()], "wrong wrapped Sign inventory")
    for name, kind, args, repeat in samples():
        owner, _, token, _ = WRAPPERS[kind]
        actual = sites[name]
        prefix = 1 if kind == "Half" else 2
        require(len(actual) == prefix + repeat and len({v[0] for v in actual}) == 1 and
                len({v[1] for v in actual}) == len(actual), "wrong physical call count")
        loaders = ["06000D54"] if kind == "Half" else ["06000D4A", "06007D5E"]
        require([v[3] for v in actual[:prefix]] == loaders and
                all(v[4] == LOADERS[v[3]][0] for v in actual[:prefix]), "wrong operand source")
        # Read the caller-local value type token from the matching operand loader.
        source = actual[prefix - 1][5]
        require(source.startswith("000111") and source.endswith("07" if kind == "Half" else "0D"),
                "wrong operand loader signature")
        if kind == "NFloat":
            require(actual[0][5] == "00010D0A", "wrong double input signature")
        require(all(v[3:5] == [token, owner + "::Sign"] and v[5] == "000108" + source[4:-2]
                    for v in actual[prefix:]), "wrong wrapped Sign declaration")
        for value, bits in zip(rows[name], args, strict=True):
            nan, zero = classes(kind, bits)
            require((value == 17) == nan and (value == 0) == zero, "inconsistent oracle branch")
    return dll, rows, sites


def check(rows, sites, sha, dispatch, log, mode, selected=None):
    routes, events = iter(dispatch), []
    for name, kind, args, repeat in samples():
        if selected is not None and name not in selected:
            continue
        entry = "Entry::" + name
        managed = mode == "facade" or (mode == "fixed" and kind == "Half")
        owner, _, target, handler = WRAPPERS[kind]
        for bits in args:
            nan, zero = classes(kind, bits)
            calls = sites[name]
            if repeat == 2 and nan:
                calls = calls[:-1]
            for caller, offset, raw, token, method, _ in calls:
                require(next(routes, None) == [entry, offset, "28", raw, entry, caller], "wrong primary")
                actual = next(routes, None)
                if token != target:
                    _, code, argument = LOADERS[token]
                    require(actual == [entry, offset, code, argument, entry, caller], "wrong operand loader")
                    continue
                if not managed:
                    require(actual == [entry, offset, "100E5", handler, entry, caller], "wrong native Sign")
                    continue
                require(actual == [method, offset, "20001" if nan else "20000", target, entry, caller],
                        "wrong managed Sign")
                root = [entry, sha, caller, offset, raw, CORE, token, owner + "::Sign"]
                events.extend([root + ["enter"], *wrapped_events(entry, kind, nan, zero),
                               root + ["unwind" if nan else "return"]])
    require(next(routes, None) is None, "unexpected dispatch")
    require(events == [line.split("\t") for line in log.read_text(encoding="utf8").splitlines()],
            "wrong Sign forwarding or exception tree")
    return len(events), sum(row[-1] == "throw" for row in events)


def verify(baseline, prefer, removed, runtime, fixture, out):
    dll, rows, sites = read_fixture(fixture)
    files = framework(runtime)
    interop = runtime / "System.Runtime.InteropServices.dll"
    require(digest(interop) == INTEROP, "wrong interop facade")
    stages = [("baseline", baseline)]
    if prefer:
        stages.append(("prefer", prefer))
    stages.append(("removed", removed))
    paths = [dll, fixture / "oracle.tsv", fixture / "sites.tsv", *files, interop,
             *(h / (n + ".exe") for _, h in stages for n in ("bcl_audit_host", "priority_plain"))]
    hashes = {p: digest(p) for p in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    expected = {(name, x): (v, 0) for name, answers in rows.items() for x, v in zip(INPUTS, answers, strict=True)}
    for label, hosts in stages:
        for group, images in (("fixed", files), ("facade", [interop, *files])):
            prefix = label + "-" + group
            actual, dispatch, log = invoke(hosts, out, prefix, images, dll, rows)
            require(actual == expected, prefix + " wrong result")
            n, throws = check(rows, sites, hashes[dll], dispatch, log, "legacy" if label == "baseline" else group)
            print("PASS", prefix, len(actual), "rows", len(dispatch), "dispatches", n, "events", throws, "throws",
                  flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "changed Sign inputs")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--prefer", type=Path)
    for key in ("baseline", "removed", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    options = parser.parse_args()
    options.out = options.out.resolve()
    options.out.mkdir(parents=True)
    prepare(options.out)
    verify(options.baseline, options.prefer, options.removed, options.runtime, options.out, options.out)
