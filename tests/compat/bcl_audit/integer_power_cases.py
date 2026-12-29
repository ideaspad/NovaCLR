"""IsPow2 and signed native magnitude tests on Windows x64 with SDK 10.0.403.

Run from the checkout root with --runtime FX10.0.14 --out NEW --baseline OLD
--prefer LINKED --removed FINAL [--recovery C11_EXE]. Each build provides
priority_plain.exe and bcl_audit_host.exe from the same source version.
"""
import argparse
import os
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from rotate_cases import ORACLE
from scalar_cases import framework


BITS = "System.Numerics.BitOperations"
# Prefix -> argument type, CLI tag, operation, definition RID, prior handler, fixed MemberRef RID.
TARGETS = {
    "BitsInt32": ("Int32", 8, "IsPow2", 0x2CEC, 0x2F08, 0x2D78),
    "BitsInt64": ("Int64", 10, "IsPow2", 0x2CEE, 0x2F0A, 0x2D79),
    "BitsUInt64": ("UInt64", 11, "IsPow2", 0x2CEF, 0x2F0B, 0x2D7E),
    "BitsIntPtr": ("IntPtr", 24, "IsPow2", 0x2CF0, 0x2F18, 0x2D7A),
    "BitsUIntPtr": ("UIntPtr", 25, "IsPow2", 0x2CF1, 0x2F19, 0x2D86),
    "Signed": ("IntPtr", 24, "IsPow2", 0x1870, 0x16, 0x35C1),
    "Unsigned": ("UIntPtr", 25, "IsPow2", 0x29FC, 0x17, 0x35C5),
    "Max": ("IntPtr", 24, "MaxMagnitude", 0x18A4, 0x18, 0x35C6),
    "Min": ("IntPtr", 24, "MinMagnitude", 0x18A6, 0x1A, 0x35C7),
}
CONTROL = {"BitsUInt32": ("UInt32", 9, "IsPow2", 0x2CED, 0x0F, None)}


def declaration(prefix, spec):
    scalar, tag, operation, rid, handler, raw = spec
    bits = prefix.startswith("Bits")
    owner = BITS if bits else "System." + scalar
    code = "10003" if raw is None else "100E5" if bits else "10057"
    signature = f"000102{tag:02X}" if operation == "IsPow2" else "0002181818"
    return f"06{rid:06X}", owner + "::" + operation, signature, (code, f"{handler:08X}")


def children(entry, token, tie):
    if token in ("06001870", "060029FC"):
        site = "IL_0001"
        child = "06002CF0" if token == "06001870" else "06002CF1"
        member = BITS + "::IsPow2"
    elif token in ("060018A4", "060018A6") and tie:
        site, child, member = "IL_002D", "0600189B", "System.IntPtr::IsNegative"
    else:
        return []
    frame = [entry, CORE, token, site, child, CORE, child, member]
    return [frame + ["enter"], frame + ["return"]]


def variants(scalar, tag, operation):
    if operation == "IsPow2":
        width = 32 if tag in (8, 9) else 64
        bit = f"(1UL << (x & {width - 1}))"
        for key, expr in (
                ("Raw", "x"), ("Shift", bit), ("Lower", bit + " - 1"), ("Higher", bit + " + 1"),
                ("Dense", "0x91C5FE478003F2ADUL ^ (ulong)x"), ("High", f"1UL << (x + {width - 2})")):
            yield key, f"({scalar})({expr})", "", ()
        return
    # On this x64 runtime IntPtr.MinValue exits before the equal-magnitude
    # branch. Each row specifies the exact inputs reaching IsNegative.
    large = "(nint)((1L << 40) + x)"
    minimum = "(nint)long.MinValue"
    for key, args, ties in (
            ("Raw", "(nint)x, " + ("1" if operation == "MaxMagnitude" else "-1"), (1, -1)),
            ("Swap", "1, (nint)x", (1, -1)),
            ("Opposite", f"{large}, -{large}", INPUTS),
            ("Reverse", f"-{large}, {large}", INPUTS),
            ("Equal", "(nint)x, (nint)x", INPUTS),
            ("Zero", "(nint)x, 0", (0,)),
            ("MinFirst", f"{minimum}, (nint)x", ()),
            ("MinLast", f"(nint)x, {minimum}", ()),
            ("MinBoth", f"{minimum}, {minimum}", ()),
            ("Adjacent", f"{large}, -{large} - 1", ())):
        yield key, args, "", ties
        yield key + "Upper", args, " >> 32", ties


def prepare(out):
    source = ["using System;", "public static class Entry", "{"]
    specs = {}
    for prefix, spec in (TARGETS | CONTROL).items():
        scalar, tag, operation, *_ = spec
        token, member, signature, legacy = declaration(prefix, spec)
        for mode, args, shift, ties in variants(scalar, tag, operation):
            name = prefix + mode
            call = member.replace("::", ".") + f"({args})"
            result = call + " ? 1 : 0" if operation == "IsPow2" else f"(int)({call}{shift})"
            source.append(f"    public static int {name}(int x) => unchecked({result});")
            specs[name] = token, member, signature, legacy, prefix in CONTROL, ties
    source.append(ORACLE)
    source.extend(f"        Row(nameof({name}), {name});" for name in specs)
    source += ["    }", "}"]
    caller = build(out / "caller", "IntegerPower", "\n".join(source),
                   "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, check=True, timeout=120)
    core, *metadata = proc.stderr.decode("utf-8").splitlines()
    require(digest(Path(core)) == CORE, "wrong reference implementation")
    (out / "oracle.tsv").write_bytes(proc.stdout)
    disabled = subprocess.run(proc.args, capture_output=True, check=True, timeout=120,
                              env={**os.environ, "DOTNET_EnableHWIntrinsic": "0"})
    (out / "oracle-no-hw.tsv").write_bytes(disabled.stdout)
    require((proc.stdout, proc.stderr) == (disabled.stdout, disabled.stderr), "hardware-dependent oracle")
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    table = [line.split("\t") for line in proc.stdout.decode("ascii").splitlines()]
    require(len(table) == len(specs) == 88 and
            [row[1] for row in table if len(row) == 7 and row[0] == "Entry"] == list(specs),
            "oracle inventory")
    sites = {name: site for name, *site in (line.split("\t") for line in metadata)}
    require(len(metadata) == len(sites) == len(specs) and list(sites) == list(specs), "callsite inventory")
    for name, site in sites.items():
        require(len(site) == 7 and tuple(site[3:6]) == specs[name][:3] and site[6], "wrong definition " + name)
    return caller, sites, specs, {n: list(map(int, values)) for _, n, *values in table}


def check_group(hosts, folder, caller, sites, specs, rows, label, images, route):
    observed, dispatch, managed = invoke(hosts, folder, label, images, caller, rows)
    image = digest(caller)
    expected, frames = [], []
    passed = 0
    for name, values in rows.items():
        target, member, _, legacy, control, ties = specs[name]
        action = "legacy" if control else route
        require([observed[name, x] for x in INPUTS] == answers(name, values, action),
                f"{folder}/{label} results {name}")
        if action == "reject":
            continue
        passed += len(INPUTS)
        if control and name.endswith("Raw"):
            continue
        entry = "Entry::" + name
        method, position, operand = sites[name][:3]
        call = [entry, position, "28", operand, entry, method]
        if action == "legacy":
            reply = [entry, position, *legacy, entry, method]
        else:
            reply = [member, position, "20000", target, entry, method]
            root = [entry, image, method, position, operand, CORE, target, member]
            for x in INPUTS:
                frames.append(root + ["enter"])
                frames.extend(children(entry, target, x in ties))
                frames.append(root + ["return"])
        expected.extend([call, reply] * len(INPUTS))
    require(dispatch == expected, f"{folder}/{label} wrong dispatch")
    require([line.split("\t") for line in managed.read_text().splitlines()] == frames,
            f"{folder}/{label} wrong nested calls")
    result = (folder.name, label, route, passed, len(observed) - passed, len(frames))
    print("PASS", *result, flush=True)
    return "\t".join(map(str, result))



def check_identity(hosts, folder, caller, sites, specs, rows, fx):
    """Retarget only private copies of the caller. Never modify a runtime image."""
    folder.mkdir()
    source = caller.read_bytes()
    native = ["Signed", "Unsigned", "Max", "Min"]
    bits = [key for key in TARGETS if key.startswith("Bits")]
    # The string heap shares the IntPtr suffix with UIntPtr. CLI signature
    # blobs can also be shared. Select only the affected native owner rows.
    require(source.count(b"IntPtr\x00") == 1, "unexpected IntPtr string layout")
    for label, before, after, keys in (
            ("wrong-owner", b"\x00UIntPtr\x00", b"\x00UInt128\x00", native),
            ("wrong-namespace", b"\x00System.Numerics\x00", b"\x00System.Numerixs\x00", bits),
            ("wrong-argument", bytes.fromhex("0400010218"), bytes.fromhex("0400010219"), ["Signed"]),
            ("wrong-result", bytes.fromhex("050002181818"), bytes.fromhex("050002191818"), ["Max", "Min"]),
            ("wrong-assembly", b"\x00System.Runtime\x00", b"\x00System.RunXime\x00", TARGETS),
            ("restored", None, None, TARGETS)):
        image = caller
        if before is not None:
            require(len(before) == len(after) and source.count(before) == 1, "unexpected layout " + label)
            image = folder / label / caller.name
            image.parent.mkdir()
            image.write_bytes(source.replace(before, after))
        selected = {key + "Raw": rows[key + "Raw"] for key in keys}
        route = "managed" if before is None else "reject"
        yield check_group(hosts, folder, image, sites, specs, selected, label, fx, route)


def run(options):
    out = options.out.resolve()
    out.mkdir(parents=True)
    facade, core = framework(options.runtime.resolve())
    caller, sites, specs, rows = prepare(out)
    builds = {name: getattr(options, name).resolve() for name in ("baseline", "prefer", "removed")}
    inputs = [Path(__file__), facade, core, caller, out / "sites.tsv", out / "oracle.tsv", out / "oracle-no-hw.tsv"]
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
    summary.extend(check_identity(builds["removed"], out / "identity", caller, sites, specs, rows, [facade, core]))
    if options.recovery:
        args = [options.recovery.resolve(), caller, facade, core]
        for name in specs:
            if name.endswith("Raw"):
                args.extend([name, *sites[name][:2], *map(str, rows[name])])
        proc = subprocess.run(args, capture_output=True, timeout=240)
        (out / "recovery.log").write_bytes(proc.stdout + proc.stderr)
        require(proc.returncode == 0 and b"PASS accepted=156 rejected=324 stale=10" in proc.stdout,
                f"recovery failed, see {out / 'recovery.log'}")
    require(all(digest(p) == h for p, h in hashes.items()), "input changed during run")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "out", "baseline", "prefer", "removed"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--recovery", type=Path)
    run(parser.parse_args())
