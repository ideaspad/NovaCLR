"""Integer population counts, native rotations and predicates on Windows x64.

python -B tests/compat/bcl_audit/integer_bits_cases.py --runtime FX --out NEW
    --baseline OLD --prefer LINKED --removed FINAL [--recovery C11_EXE]
The three host pairs must share all earlier migrations. SDK 10.0.403, FX 10.0.14.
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
# Prefix -> owner, CLI tag, operation, definition RID, old handler, fixed MemberRef RID.
TARGETS = {
    "SByte": ("SByte", 4, "PopCount", 0x1D25, 0x3004, 0x3750),
    "Byte": ("Byte", 5, "PopCount", 0xDA7, 0x3005, 0x3764),
    "Int16": ("Int16", 6, "PopCount", 0x15F1, 0x3006, 0x3772),
    "UInt16": ("UInt16", 7, "PopCount", 0x2778, 0x3007, 0x3786),
    "UInt32": ("UInt32", 9, "PopCount", 0x2809, 0x3009, 0x37A8),
    "Int64": ("Int64", 10, "PopCount", 0x1715, 0x300A, 0x37B6),
    "UInt64": ("UInt64", 11, "PopCount", 0x289A, 0x300B, 0x37CA),
    "IntPtr": ("IntPtr", 24, "PopCount", 0x1865, 0x28, 0x35D0),
    "UIntPtr": ("UIntPtr", 25, "PopCount", 0x29F1, 0x29, 0x35D4),
    "Bits64": ("UInt64", 11, "PopCount", 0x2CFE, 0x300B, 0x2D82),
    "BitsNative": ("UIntPtr", 25, "PopCount", 0x2CFF, 0x3019, 0x2D8B),
    "IntPtrLeft": ("IntPtr", 24, "RotateLeft", 0x1866, 0x2C, 0x35D6),
    "IntPtrRight": ("IntPtr", 24, "RotateRight", 0x1867, 0x2E, 0x35D7),
    "UIntPtrLeft": ("UIntPtr", 25, "RotateLeft", 0x29F2, 0x2D, 0x35D9),
    "UIntPtrRight": ("UIntPtr", 25, "RotateRight", 0x29F3, 0x2F, 0x35D8),
    "Negative": ("IntPtr", 24, "IsNegative", 0x189B, 0x0E, 0x35BD),
    "Positive": ("IntPtr", 24, "IsPositive", 0x189F, 0x10, 0x35BE),
    "Even": ("IntPtr", 24, "IsEvenInteger", 0x1895, 0x12, 0x35BF),
    "Odd": ("IntPtr", 24, "IsOddInteger", 0x189E, 0x14, 0x35C0),
    "UnsignedEven": ("UIntPtr", 25, "IsEvenInteger", 0x2A21, 0x13, 0x35C3),
    "UnsignedOdd": ("UIntPtr", 25, "IsOddInteger", 0x2A2A, 0x15, 0x35C4),
}
CONTROLS = {
    "Int32": ("Int32", 8, "PopCount", 0x1683, 9, None),
    "Bits32": ("UInt32", 9, "PopCount", 0x2CFD, 9, None),
    "SignedPower": ("IntPtr", 24, "IsPow2", 0x1870, 0x16, None),
    "UnsignedPower": ("UIntPtr", 25, "IsPow2", 0x29FC, 0x17, None),
}


def declaration(prefix, spec):
    owner, tag, op, rid, handler, _ = spec
    bits = prefix.startswith("Bits")
    member = (BITS if bits else "System." + owner) + "::" + op
    opcode = "10003" if handler == 9 else "10057" if handler < 256 else "100E5"
    result = 2 if op.startswith("Is") else 8 if bits else tag
    sig = f"0002{tag:02X}{tag:02X}08" if op.startswith("Rotate") else f"0001{result:02X}{tag:02X}"
    return f"06{rid:06X}", member, sig, (opcode, f"{handler:08X}")


def events(root):
    """Reconstruct exact CoreLib frames, including the actual capability service."""
    entry, _, _, _, _, _, token, member = root
    frames = [root]

    def child(site, definition, method):
        return [entry, CORE, frames[-1][6], site, definition, CORE, definition, method]

    middle = []
    op = member.split("::")[1]
    if op == "PopCount":
        if token not in ("06002CFE", "06002CFF"):
            offset = "IL_0002" if token in ("06001D25", "060015F1") else "IL_0001"
            native = token in ("06001865", "060029F1")
            wide = token in ("06001715", "0600289A")
            token = "06002CFF" if native else "06002CFE" if wide else "06002CFD"
            frames.append(child(offset, token, BITS + "::PopCount"))
        if token == "06002CFF":
            token = "06002CFE"
            frames.append(child("IL_0002", token, BITS + "::PopCount"))
        wide = token == "06002CFE"
        probe = child("IL_0000", "06007843" if wide else "06007841",
                      "System.Runtime.Intrinsics.X86.Popcnt" + ("+X64" if wide else "") + "::get_IsSupported")
        fallback = child("IL_0013" if wide else "IL_0012", "06002D15" if wide else "06002D14",
                         BITS + "::<PopCount>g__SoftwareFallback|" + ("23_0" if wide else "22_0"))
        middle = [probe + ["service"], fallback + ["enter"], fallback + ["return"]]
    elif op.startswith("Rotate"):
        left = op == "RotateLeft"
        frames.append(child("IL_0002", "06002D08" if left else "06002D0B", BITS + "::" + op))
        frames.append(child("IL_0003", "06002D07" if left else "06002D0A", BITS + "::" + op))
    return [f + ["enter"] for f in frames] + middle + [f + ["return"] for f in reversed(frames)]


def prepare(out):
    source = ["using System;", "public static class Entry", "{"]
    specs = {}
    for prefix, spec in (TARGETS | CONTROLS).items():
        owner, tag, op, *_ = spec
        token, member, signature, legacy = declaration(prefix, spec)
        call = member.replace("::", ".")
        if op.startswith("Rotate"):
            left = f"({owner})(0x91C5FE478003F2ADUL ^ (ulong)x)"
            variants = {"Raw": f"{left}, x", "Wrap": f"{left}, x + 64"}
        else:
            variants = {"Raw": f"({owner})x", "Dense": f"({owner})(0x91C5FE478003F2ADUL ^ (ulong)x)"}
            shift = {4: 7, 5: 7, 6: 15, 7: 15, 8: 31, 9: 31}.get(tag, 32)
            variants["Shift"] = f"({owner})((long)x << {shift})"
        for mode, args in variants.items():
            for suffix, shift in (("Low", ""), ("High", " >> 32")):
                if shift and not op.startswith("Rotate"):
                    continue
                name = prefix + mode + suffix
                expr = f"{call}({args})"
                result = expr + " ? 1 : 0" if op.startswith("Is") else f"(int)({expr}{shift})"
                source.append(f"    public static int {name}(int x) => unchecked({result});")
                specs[name] = (token, member, signature, legacy, prefix in CONTROLS)
    source.append(ORACLE)
    source.extend(f"        Row(nameof({name}), {name});" for name in specs)
    source += ["    }", "}"]
    caller = build(out / "caller", "IntegerBits", "\n".join(source),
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
    require(len(table) == len(specs) == 79 and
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
        target, member, _, legacy, control = specs[name]
        action = "legacy" if control else route
        # The Int32 IR path resolves a supplied facade before choosing its
        # intrinsic. The UInt32 BitOperations signature does not enter that
        # all-Int32 path and keeps its intrinsic even with only the facade.
        if control and member == "System.Int32::PopCount" and label == "facade-only":
            action = "reject"
        require([observed[name, x] for x in INPUTS] == answers(name, values, action),
                f"{folder}/{label} results {name}")
        if action == "reject":
            continue
        passed += len(INPUTS)
        # A direct i32 intrinsic needs no typed dispatch. The same calls
        # after an i64 operation still require the IntegerOp observer.
        if control and legacy[0] == "10003" and name.endswith("RawLow"):
            continue
        entry = "Entry::" + name
        method, position, operand = sites[name][:3]
        call = [entry, position, "28", operand, entry, method]
        if action == "legacy":
            reply = [entry, position, *legacy, entry, method]
        else:
            reply = [member, position, "20000", target, entry, method]
            frames.extend(events([entry, image, method, position, operand, CORE, target, member]) * len(INPUTS))
        expected.extend([call, reply] * len(INPUTS))
    require(dispatch == expected, f"{folder}/{label} wrong dispatch")
    require([line.split("\t") for line in managed.read_text().splitlines()] == frames,
            f"{folder}/{label} wrong nested calls")
    result = (folder.name, label, route, passed, len(observed) - passed, len(frames))
    print("PASS", *result, flush=True)
    return "\t".join(map(str, result))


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
    if options.recovery:
        args = [options.recovery.resolve(), caller, facade, core]
        for name in specs:
            if name.endswith("RawLow"):
                args.extend([name, *sites[name][:2], *map(str, rows[name])])
        proc = subprocess.run(args, capture_output=True, timeout=240)
        (out / "recovery.log").write_bytes(proc.stdout + proc.stderr)
        require(proc.returncode == 0 and b"PASS accepted=426 rejected=774 stale=25" in proc.stdout,
                f"recovery failed, see {out / 'recovery.log'}")
    require(all(digest(p) == h for p, h in hashes.items()), "input changed during run")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "out", "baseline", "prefer", "removed"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--recovery", type=Path)
    run(parser.parse_args())
