"""Integer Max, Min and Sign migration on Windows x64, .NET 10.0.14.

python -B tests/compat/bcl_audit/integer_extrema_cases.py --runtime FX --out NEW
    --baseline OLD --prefer LINKED --removed FINAL [--recovery C11_EXE]
Each directory contains priority_plain.exe and bcl_audit_host.exe.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from rotate_cases import ORACLE
from scalar_cases import framework


# CLI tag, wrapper and Math MethodDef RIDs in Max, Min, Sign order.
# Int32 remains on the existing IR path. Math has no unsigned Sign.
TYPES = {
    "SByte": (4, (0x1D49, 0x1D4B, 0x1D4D), (0x66A, 0x678, 0x68F)),
    "Byte": (5, (0xDCB, 0xDCD, 0xDCF), (0x663, 0x671)),
    "Int16": (6, (0x1615, 0x1617, 0x1619), (0x666, 0x674, 0x68B)),
    "UInt16": (7, (0x279C, 0x279E, 0x27A0), (0x66C, 0x67A)),
    "UInt32": (9, (0x282D, 0x282F, 0x2831), (0x66D, 0x67B)),
    "Int64": (10, (0x1739, 0x173B, 0x173D), (0x668, 0x676, 0x68D)),
    "UInt64": (11, (0x28BE, 0x28C0, 0x28C2), (0x66E, 0x67C)),
    "IntPtr": (24, (0x1887, 0x1889, 0x188B), (0x669, 0x677, 0x68E)),
    "UIntPtr": (25, (0x2A13, 0x2A15, 0x2A17), (0x66F, 0x67D)),
}
OPS = ("Max", "Min", "Sign")


def patterns(tag, op):
    wide = tag >= 10
    left = "((long)x << 32 | (uint)x)" if wide else "x"
    # Isolate the sign bit of a narrow argument and distinguish the two
    # halves of a wide one. Include the minimum value and its complement.
    shift = {4: 7, 5: 7, 6: 15, 7: 15, 9: 31}.get(tag, 32)
    edge = "((long)x << 32)" if wide else f"(x << {shift})"
    if op == "Sign":
        yield "Basic", left, None
        yield "Boundary", edge, None
        return
    other = "~(" + left + ")"
    yield "Basic", left, other
    yield "Swap", other, left
    yield "Equal", left, left
    yield "Zero", left, "0"
    yield "Boundary", edge, "~" + edge


def prepare(out):
    source = ["using System;", "public static class Entry", "{"]
    specs = {}
    for owner, (tag, wrapper, math) in TYPES.items():
        for direct, methods in ((False, wrapper), (True, math)):
            for index, rid in enumerate(methods):
                op = OPS[index]
                decl = "Math" if direct else owner
                member = f"System.{decl}::{op}"
                prefix = ("Math" if direct else "") + owner + op
                target = f"06{rid:06X}"
                if not direct and tag >= 24:
                    old = ("10057", f"{(8, 6, 12)[index] + (tag & 1):08X}")
                else:
                    old = ("100E5", f"0000{3-index:02X}{tag:02X}")
                for case, left, right in patterns(tag, op):
                    args = ", ".join(f"({owner})({v})" for v in (left, right) if v is not None)
                    for suffix, shift in (("Low", ""), ("High", " >> 32")):
                        if shift and (tag < 10 or op == "Sign"):
                            continue
                        name = prefix + case + suffix
                        call = f"{decl}.{op}({args})"
                        source.append(f"    public static int {name}(int x) => unchecked((int)({call}{shift}));")
                        specs[name] = (member, target, tag, old)
    source.append(ORACLE)
    source.extend(f"        Row(nameof({name}), {name});" for name in specs)
    source += ["    }", "}"]
    caller = build(out / "caller", "IntegerExtrema", "\n".join(source),
                   "<OutputType>Exe</OutputType>" + PROJECT)
    ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         capture_output=True, check=True, timeout=120)
    core, *metadata = ref.stderr.decode("utf-8").splitlines()
    require(digest(Path(core)) == CORE, "wrong reference implementation")
    (out / "oracle.tsv").write_bytes(ref.stdout)
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    table = [line.split("\t") for line in ref.stdout.decode("ascii").splitlines()]
    require(len(table) == len(specs) == 286 and
            [row[1] for row in table if len(row) == 7 and row[0] == "Entry"] == list(specs),
            "oracle inventory")
    sites = {name: site for name, *site in (line.split("\t") for line in metadata)}
    require(len(metadata) == len(sites) == len(specs) and list(sites) == list(specs), "callsite inventory")
    for name, site in sites.items():
        member, target, tag, _ = specs[name]
        signature = f"000108{tag:02X}" if member.endswith("::Sign") else "0002" + f"{tag:02X}" * 3
        require(len(site) == 7 and site[3:6] == [target, member, signature], "wrong definition " + name)
    return caller, sites, specs, {n: list(map(int, values)) for _, n, *values in table}


def children(member, target, tag):
    owner, op = member.split("::")
    if owner != "System.Math":
        methods = TYPES[owner[7:]][2]
        if OPS.index(op) >= len(methods):
            return
        token = f"06{methods[OPS.index(op)]:06X}"
        yield target, "IL_0001" if op == "Sign" else "IL_0002", token, "System.Math::" + op
        target = token
    # Narrow signed overloads delegate to Math.Sign(Int32).
    if op == "Sign" and tag in (4, 6):
        yield target, "IL_0001", "0600068C", "System.Math::Sign"


def check_group(hosts, folder, caller, sites, specs, rows, label, images, route):
    observed, dispatch, managed = invoke(hosts, folder, label, images, caller, rows)
    image = digest(caller)
    expected, events = [], []
    bodies = {site[3]: bytes.fromhex(site[6]) for site in sites.values()}
    require(len(bodies) == 49, "root inventory")
    for name, values in rows.items():
        member, target, tag, legacy = specs[name]
        require([observed[name, x] for x in INPUTS] == answers(name, values, route),
                f"{folder}/{label} results {name}")
        if route == "reject":
            continue
        entry = "Entry::" + name
        method, position, operand = sites[name][:3]
        call = [entry, position, "28", operand, entry, method]
        if route == "legacy":
            reply = [entry, position, *legacy, entry, method]
        else:
            reply = [member, position, "20000", target, entry, method]
            chain = [[entry, image, method, position, operand, CORE, target, member]]
            for parent, site, child, nested in children(member, target, tag):
                pos = int(site[3:], 16)
                require(bodies[parent][pos:pos + 5] == b"\x28" + bytes.fromhex(child)[::-1],
                        "wrong nested call " + name)
                chain.append([entry, CORE, parent, site, child, CORE, child, nested])
            events.extend(([f + ["enter"] for f in chain] +
                           [f + ["return"] for f in reversed(chain)]) * len(INPUTS))
        expected.extend([call, reply] * len(INPUTS))
    require(dispatch == expected, f"{folder}/{label} wrong dispatch")
    require([line.split("\t") for line in managed.read_text().splitlines()] == events,
            f"{folder}/{label} wrong nested calls")
    passed = len(expected) // 2
    result = (folder.name, label, route, passed, len(observed) - passed, len(events))
    print("PASS", *result, flush=True)
    return "\t".join(map(str, result))


def run(options):
    out = options.out.resolve()
    out.mkdir(parents=True)
    facade, core = framework(options.runtime.resolve())
    caller, sites, specs, rows = prepare(out)
    builds = {name: getattr(options, name).resolve() for name in ("baseline", "prefer", "removed")}
    inputs = [Path(__file__), facade, core, caller, out / "sites.tsv", out / "oracle.tsv"]
    inputs.extend(path / host for path in builds.values() for host in ("priority_plain.exe", "bcl_audit_host.exe"))
    if options.recovery:
        inputs.append(options.recovery.resolve())
    hashes = {p: digest(p) for p in inputs}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    summary = ["phase\tcase\troute\tmatched\trejected5\tmanaged_events"]
    for phase, hosts in builds.items():
        folder = out / phase
        folder.mkdir()
        full = "legacy" if phase == "baseline" else "managed"
        absent = "reject" if phase == "removed" else "legacy"
        for label, images, route in (
                ("full", [facade, core], full), ("bare", [], absent), ("core-only", [core], absent),
                ("facade-only", [facade], "legacy" if phase == "baseline" else "reject")):
            summary.append(check_group(hosts, folder, caller, sites, specs, rows, label, images, route))
    if options.recovery:
        args = [options.recovery.resolve(), caller, facade, core]
        for name in specs:
            if name.endswith("BasicLow"):
                args.extend([name, *sites[name][:2], *map(str, rows[name])])
        proc = subprocess.run(args, capture_output=True, timeout=240)
        (out / "recovery.log").write_bytes(proc.stdout + proc.stderr)
        require(proc.returncode == 0 and b"PASS accepted=588 rejected=1764 stale=49" in proc.stdout,
                f"recovery failed, see {out / 'recovery.log'}")
    require(all(digest(p) == h for p, h in hashes.items()), "input changed during run")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "out", "baseline", "prefer", "removed"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--recovery", type=Path)
    run(parser.parse_args())
