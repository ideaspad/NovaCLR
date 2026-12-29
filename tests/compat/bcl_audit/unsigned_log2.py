"""Audit .NET 10.0.14 integer Log2 and LeadingZeroCount on Windows x64.

python -B tests/compat/bcl_audit/unsigned_log2.py --hosts BIN --out NEW
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from migration import require
from power_guard import changed
from rotate_cases import ORACLE
from scalar_cases import framework
from sum_il import PATCH, SDK


BITS = "System.Numerics.BitOperations"
ISA = "System.Runtime.Intrinsics.X86."
# Owner, CLI tag, bit width, Log2 and LeadingZeroCount MethodDef RIDs.
WRAPPERS = (
    ("Byte", 5, 8, 0xDB3, 0xDA6),
    ("UInt16", 7, 16, 0x2784, 0x2777),
    ("UInt32", 9, 32, 0x2815, 0x2808),
    ("UInt64", 11, 64, 0x28A6, 0x2899),
    ("UIntPtr", 25, 64, 0x29FD, 0x29F0),
    ("SByte", 4, 8, None, 0x1D24),
    ("Int16", 6, 16, None, 0x15F0),
    ("Int64", 10, 64, None, 0x1714),
    ("IntPtr", 24, 64, None, 0x1864),
)


def cases():
    for prefix, op, base in (("Log", "Log2", 0x2CF8), ("Lead", "LeadingZeroCount", 0x2CF5)):
        for owner, tag, width, log, lead in WRAPPERS:
            rid = log if op == "Log2" else lead
            if rid:
                yield (prefix + owner, f"{owner}.{op}(({owner})x)", width, f"0600{rid:04X}",
                       f"System.{owner}::{op}", f"0001{tag:02X}{tag:02X}")
        for suffix, operand, tag, index in (("Wide", "(ulong)x", 11, 1), ("Native", "(nuint)x", 25, 2),
                                            ("IR", "(uint)x", 9, 0)):
            yield (prefix + suffix, f"{BITS}.{op}({operand})", 64 if index else 32,
                   f"0600{base + index:04X}", f"{BITS}::{op}", f"000108{tag:02X}")
        # Triples of adjacent bit positions cover all 64 high/low-word branches.
        for shift in range(1, 65, 3):
            yield (prefix + f"Bit{shift}", f"{BITS}.{op}(1UL << (x + {shift}))", 64,
                   f"0600{base + 1:04X}", f"{BITS}::{op}", "0001080B")


def reference(dotnet, out):
    source = ["using System;", "public static class Entry", "{"]
    specs = {}
    for name, call, width, token, method, sig in cases():
        source.append(f"    public static int {name}(int x) => unchecked((int){call});")
        specs[name] = token, method, sig, width
    source.append(ORACLE)
    source.extend(f"        Row(nameof({name}), {name});" for name in specs)
    source.extend(["    }", "}"])
    (out / "Entry.cs").write_text("\n".join(source), encoding="ascii")
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    subprocess.run([dotnet, compiler, "-nologo", "-langversion:14", "-nostdlib+", "-noconfig", "-optimize+",
                    "-deterministic+", "-warnaserror+", "-out:Entry.dll",
                    *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], "Entry.cs"],
                   cwd=out, timeout=120, check=True)
    caller = out / "Entry.dll"
    command = [dotnet, "exec", "--fx-version", PATCH, caller]
    config = '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"%s"}}}'
    (out / "Entry.runtimeconfig.json").write_text(config % PATCH, encoding="ascii")
    result = subprocess.run(command, cwd=out, capture_output=True, check=True, timeout=90)
    software = subprocess.run(command, cwd=out, capture_output=True, check=True, timeout=90,
                              env={**os.environ, "DOTNET_EnableHWIntrinsic": "0"})
    require((result.stdout, result.stderr) == (software.stdout, software.stderr), "reference backend mismatch")
    (out / "oracle.tsv").write_bytes(result.stdout)
    (out / "sites.tsv").write_bytes(result.stderr)
    core, *calls = result.stderr.decode("utf-8").splitlines()
    require(digest(Path(core)) == CORE, "unexpected reference image")
    sites = {n: rest for n, *rest in (line.split("\t") for line in calls)}
    rows = [line.split("\t") for line in result.stdout.decode("ascii").splitlines()]
    require(len(calls) == len(sites) == len(specs) == len(rows) == 64, "incomplete inventory")
    require(list(sites) == list(specs) == [r[1] for r in rows if len(r) == 7 and r[0] == "Entry"], "row order")
    for name, site in sites.items():
        require(len(site) == 7 and tuple(site[3:6]) == specs[name][:3] and site[6], "wrong definition " + name)
    values = {n: list(map(int, row)) for _, n, *row in rows}
    for prefix in ("LogBit", "LeadBit"):
        require({v for n, row in values.items() if n.startswith(prefix) for v in row} == set(range(64)),
                "incomplete bit positions")
    return caller, specs, sites, values


def trace(root, tag, width, answer):
    """Match nested calls against the exact image and the reference-selected branch."""
    entry, _, _, _, _, _, _, member = root
    op = member.split("::")[1]
    log = op == "Log2"
    output = []
    frames = []

    def edge(offset, target, name, operand=None):
        return [entry, CORE, frames[-1][6], f"IL_{offset:04X}", operand or target, CORE, target, name]

    def enter(frame):
        frames.append(frame)
        output.append(frame + ["enter"])

    def leave():
        output.append(frames.pop() + ["return"])

    def service(offset, target, name, operand=None):
        output.append(edge(offset, target, name, operand) + ["service"])

    enter(root)
    bits = BITS + "::" + op
    narrow, wide, native = (("06002CF8", "06002CF9", "06002CFA") if log else
                            ("06002CF5", "06002CF6", "06002CF7"))
    if member != bits:
        token = native if tag in (24, 25) else wide if width == 64 else narrow
        enter(edge(2 if tag in (4, 6) else 1, token, bits))
    if frames[-1][6] == native:
        enter(edge(2, wide, bits))
    if frames[-1][6] == wide:
        service(6 if log else 0, "06007835", ISA + "Lzcnt+X64::get_IsSupported")
        service(0x1B if log else 0x15, "06006C1E", ISA + "X86Base+X64::get_IsSupported")
        high = answer >= 32 if log else answer < 32
        offset = (0x41 if high else 0x38) if log else (0x42 if high else 0x3A)
        enter(edge(offset, narrow, bits))
    service(5 if log else 0, "06007833", ISA + "Lzcnt::get_IsSupported")
    if log or answer != width:
        service(0x1C if log else 0x1A, "06006C15", ISA + "X86Base::get_IsSupported")
        enter(edge(0x2B if log else 0x2E, "06002CFB", BITS + "::Log2SoftwareFallback"))
        enter(edge(0x24, "06002CEB", BITS + "::get_Log2DeBruijn"))
        leave()
        enter(edge(0x36, "06001CD9", "System.ReadOnlySpan`1::get_Item", "0A000275"))
        service(0x16, "06008364", "System.Runtime.CompilerServices.Unsafe::Add", "2B0004B3")
    while frames:
        leave()
    return output


def audit(hosts, out, caller, specs, sites, values, images):
    observed, dispatch, managed = invoke(hosts, out, "full", images, caller, values)
    events, expected = [], []
    image = digest(caller)
    for name, row in values.items():
        require([observed[name, x] for x in INPUTS] == answers(name, row, "managed"), name + " values")
        if name.endswith("IR"):
            continue
        method, offset, operand = sites[name][:3]
        token, member, sig, width = specs[name]
        entry = "Entry::" + name
        for answer in row:
            expected.extend([[entry, offset, "28", operand, entry, method],
                             [member, offset, "20000", token, entry, method]])
            events.extend(trace([entry, image, method, offset, operand, CORE, token, member],
                                int(sig[-2:], 16), width, answer))
    require(expected == dispatch, "incorrect root dispatch")
    actual = [line.split("\t") for line in managed.read_text().splitlines()]
    if events != actual:
        i = next((i for i, (a, b) in enumerate(zip(actual, events)) if a != b), min(len(actual), len(events)))
        raise ValueError(f"wrong managed event {i}, got {actual[i:i+1]}, expected {events[i:i+1]}")
    print(f"PASS {len(observed)} rows, {len(dispatch)//2} roots, "
          f"{sum(r[-1]=='enter' for r in events)} managed calls, "
          f"{sum(r[-1]=='service' for r in events)} services")


def reject(hosts, out, label, caller, images, rows, status=5):
    observed, dispatch, managed = invoke(hosts, out, label, images, caller, rows)
    require(not dispatch and not managed.stat().st_size, label + " unexpected execution")
    for name, row in rows.items():
        wanted = [(sentinel, status) for sentinel, _ in answers(name, row, "reject")]
        require([observed[name, x] for x in INPUTS] == wanted, label + " " + name)


def guards(hosts, out, caller, facade, core, sites, values):
    # Only NovaCLR sees private mutated copies. No reference process opens one.
    original = core.read_bytes()
    lead = bytes.fromhex(sites["LeadIR"][-1])
    log = bytes.fromhex(sites["LogIR"][-1])
    require(log[0x21] == 0x2C, "unexpected X86Base guard")
    getter = bytes.fromhex("7F762500041F20735600000A2A")
    for label, source, replacement, names, status in (
            ("inverted", lead, changed(lead, "inverted"), ("LeadWide", "LeadUInt32"), 5),
            ("second-entry", lead, changed(lead, "entry"), ("LeadWide", "LeadUInt32"), 5),
            ("base-guard", log, log[:0x21] + b"\x2D" + log[0x22:], ("LogWide", "LogNative"), 5),
            ("short-table", getter, getter[:6] + b"\x1F" + getter[7:], ("LogWide", "LeadWide"), 3),
            ("wrong-load", getter, b"\x7E" + getter[1:], ("LogWide", "LeadWide"), 5)):
        require(len(source) == len(replacement) and original.count(source) == 1, label + " source drift")
        with TemporaryDirectory(dir=out) as folder:
            variant = Path(folder) / core.name
            variant.write_bytes(original.replace(source, replacement))
            reject(hosts, out, label, caller, [facade, variant], {n: values[n] for n in names}, status)
    require(digest(core) == CORE, "changed platform image")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    hosts, out = args.hosts.resolve(), args.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    facade, core = framework(dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH)
    caller, specs, sites, values = reference(dotnet, out)
    # Keep the pre-existing scalar IR for direct UInt32 roots without
    # attributing their results to the nested IL observed in the wide callers.
    controls = {n: row for n, row in values.items() if n.endswith("IR")}
    observed, dispatch, managed = invoke(hosts, out, "bare", [], caller, controls)
    require(not dispatch and not managed.stat().st_size, "unregistered execution trace")
    for name, row in controls.items():
        require([observed[name, x] for x in INPUTS] == answers(name, row, "legacy"), "IR control")
    wide = {n: row for n, row in values.items() if n.endswith("Wide")}
    bad = out / "bad-signature.dll"
    blob = caller.read_bytes()
    before = bytes.fromhex("040001080B")
    require(blob.count(before) == 1, "ambiguous UInt64 signature")
    bad.write_bytes(blob.replace(before, bytes.fromhex("040001080A")))
    for label, image, deps in (("bad-signature", bad, [facade, core]), ("forwarder", caller, [facade])):
        reject(hosts, out, label, image, deps, wide)
    guards(hosts, out, caller, facade, core, sites, values)
    audit(hosts, out, caller, specs, sites, values, [facade, core])
    print("PASS two hosts, 10 unregistered controls and 70 pre-execution rejections")


if __name__ == "__main__":
    main()
