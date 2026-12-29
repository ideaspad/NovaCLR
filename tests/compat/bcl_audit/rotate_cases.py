"""Fixed-width RotateLeft/Right migration on Windows x64, SDK 10.0.403, FX 10.0.14.

python -B tests/compat/bcl_audit/rotate_cases.py --runtime FX --out NEW
    --baseline OLD --prefer LINKED --removed FINAL [--recovery C11_EXE]
Each host directory has priority_plain.exe and bcl_audit_host.exe. Prefer links
the scalar roots, while removed also drops their native selections. All stages
use one independently built caller. Any mismatch exits nonzero.

By default replay the original fixed-width migration with its native UInt64
BitOperations controls. Add --bit-operations for the later UInt64 and UIntPtr
BitOperations migration, with UInt32 intrinsics as unchanged controls.
"""
import argparse
import os
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


# type, CLI tag, bit width, RotateLeft MethodDef RID, RotateRight MethodDef RID
TYPES = (
    ("SByte", 4, 8, 0x1D26, 0x1D27),
    ("Byte", 5, 8, 0x0DA8, 0x0DA9),
    ("Int16", 6, 16, 0x15F2, 0x15F3),
    ("UInt16", 7, 16, 0x2779, 0x277A),
    ("UInt32", 9, 32, 0x280A, 0x280B),
    ("Int64", 10, 64, 0x1716, 0x1717),
    ("UInt64", 11, 64, 0x289B, 0x289C),
    # Shared native handler IDs with UInt64 wrappers in the original replay.
    ("Numerics.BitOperations", 11, 64, 0x2D07, 0x2D0A),
)
EXTRA_TYPES = (
    ("Numerics.BitOperations", 25, 64, 0x2D08, 0x2D0B),
    ("Numerics.BitOperations", 9, 32, 0x2D06, 0x2D09),
)
OPERANDS = {11: ("Bits", "UInt64"), 25: ("NativeBits", "UIntPtr"), 9: ("Bits32", "UInt32")}
WIDE_IL = {
    "06002D07": "02031F3F5F62021F4003591F3F5F64602A",
    "06002D0A": "02031F3F5F64021F4003591F3F5F62602A",
}
CHILDREN = {32: ("06002D06", "06002D09"), 64: ("06002D07", "06002D0A")}
ORACLE = r"""
    static void Row(string name, Converter<int,int> test)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, test)));
        var method = test.Method;
        var il = method.GetMethodBody().GetILAsByteArray();
        int count = 0;
        for (int i = 0; i + 4 < il.Length; ++i)
        {
            if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            var target = method.Module.ResolveMethod(raw);
            if (target.Module != typeof(object).Module || !target.IsStatic || target.IsGenericMethod)
                throw new Exception(name);
            string sig = Convert.ToHexString(method.Module.ResolveSignature(raw));
            string body = Convert.ToHexString(target.GetMethodBody().GetILAsByteArray());
            Console.Error.WriteLine($"{name}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                $"{target.MetadataToken:X8}\t{target.DeclaringType.FullName}::{target.Name}\t{sig}\t{body}");
            ++count;
        }
        if (count != 1) throw new Exception(name);
    }
    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
"""


def prepare(out, bit_operations=False):
    targets = {}
    source = ["using System;", "public static class Entry", "{"]
    for owner, tag, width, left, right in TYPES + (EXTRA_TYPES if bit_operations else ()):
        direct = owner == "Numerics.BitOperations"
        control = direct and (not bit_operations or tag == 9)
        prefix, operand = OPERANDS[tag] if direct else (owner, owner)
        for index, (operation, rid) in enumerate((("RotateLeft", left), ("RotateRight", right))):
            member = f"System.{owner}::{operation}"
            child = CHILDREN[width][index] if width in CHILDREN and (not direct or tag == 25) else None
            # Counts include negative, zero, exact-width and beyond-width values.
            # The sign bit and both halves of a wide return remain observable.
            for suffix, shift in (("Low", ""), ("High", " >> 32")):
                if width < 64 and shift:
                    continue
                for mode, count in (("Raw", "x"), ("Wrap", f"x + {width}")):
                    name = prefix + operation + mode + suffix
                    bits = "(0x91C5FE478003F2ADUL ^ (ulong)x)"
                    call = f"System.{owner}.{operation}(({operand}){bits}, {count})"
                    source.append(f"    public static int {name}(int x) => unchecked((int)({call}{shift}));")
                    # The direct UInt32 calls use IntegerOp, not MathScalar.
                    handler = (f"{10 + index:08X}" if direct and tag == 9
                               else f"0000{0x34 + index:02X}{tag:02X}")
                    targets[name] = (f"0600{rid:04X}", member, f"0002{tag:02X}{tag:02X}08",
                                     handler, child, control)
    source.append(ORACLE)
    source.extend(f"        Row(nameof({n}), {n});" for n in targets)
    source += ["    }", "}"]
    caller = build(out / "caller", "RotateClient", "\n".join(source), "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, check=True, timeout=120)
    core, *metadata = proc.stderr.decode("utf-8").splitlines()
    require(digest(Path(core)) == CORE, "unexpected oracle CoreLib")
    (out / "oracle.tsv").write_bytes(proc.stdout)
    if bit_operations:
        disabled = subprocess.run(proc.args, capture_output=True, check=True, timeout=120,
                                  env={**os.environ, "DOTNET_EnableHWIntrinsic": "0"})
        (out / "oracle-no-hw.tsv").write_bytes(disabled.stdout)
        require((disabled.stdout, disabled.stderr) == (proc.stdout, proc.stderr),
                "oracle changed when hardware intrinsics were disabled")
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    rows = [line.split("\t") for line in proc.stdout.decode("ascii").splitlines()]
    count = 56 if bit_operations else 44
    require(len(rows) == len(targets) == count and
            [row[1] for row in rows if len(row) == 7 and row[0] == "Entry"] == list(targets),
            "invalid oracle inventory")
    sites = {name: site for name, *site in (line.split("\t") for line in metadata)}
    require(len(metadata) == len(sites) == count and list(sites) == list(targets), "invalid sites")
    for name, site in sites.items():
        token, member, signature, _, child, _ = targets[name]
        require(len(site) == 7 and site[3:6] == [token, member, signature] and site[6],
                "wrong definition " + name)
        if bit_operations and token in WIDE_IL:
            require(site[6] == WIDE_IL[token], "unexpected UInt64 leaf " + name)
        if child:
            operand = bytes.fromhex(child)[::-1].hex().upper()
            expected = ("026E0328" + operand + "E02A" if signature == "0002191908"
                        else "020328" + operand + "2A")
            require(site[6] == expected, "unexpected wrapper " + name)
    return caller, sites, targets, {n: list(map(int, values)) for _, n, *values in rows}


def verify(hosts, stage, folder, images, route, caller, sites, targets, rows, bit_operations=False):
    observed, trace, managed = invoke(hosts, folder, stage, images, caller, rows)
    expected, events = [], []
    image = digest(caller)
    for name, wanted in rows.items():
        target, member, signature, handler, child, control = targets[name]
        action = "legacy" if control else route
        if bit_operations and not member.startswith("System.Numerics.BitOperations::"):
            # Older migrated wrappers must already run IL in this baseline.
            action = "managed" if stage == "full" else "reject"
        require([observed[name, x] for x in INPUTS] == answers(name, wanted, action),
                f"{folder}/{stage} result mismatch {name}")
        if action == "reject":
            continue
        method, site, operand = sites[name][:3]
        entry = "Entry::" + name
        call = [entry, site, "28", operand, entry, method]
        if action == "legacy":
            opcode = "10003" if bit_operations and control else "100E5"
            reply = [entry, site, opcode, handler, entry, method]
        else:
            reply = [member, site, "20000", target, entry, method]
            frames = [[entry, image, method, site, operand, CORE, target, member]]
            if child:
                alias = "System.Numerics.BitOperations::" + member.split("::")[1]
                offset = "IL_0003" if signature == "0002191908" else "IL_0002"
                frames.append([entry, CORE, target, offset, child, CORE, child, alias])
            chain = [f + ["enter"] for f in frames] + [f + ["return"] for f in reversed(frames)]
            events.extend(chain * len(INPUTS))
        expected.extend([call, reply] * len(INPUTS))
    require(trace == expected, f"{folder}/{stage} dispatch mismatch")
    require([line.split("\t") for line in managed.read_text().splitlines()] == events,
            f"{folder}/{stage} linked tree mismatch")
    passed = len(expected) // 2
    result = (folder.name, stage, route, passed, len(observed) - passed, len(events))
    print("PASS", *result, flush=True)
    return "\t".join(map(str, result))


def run(options):
    out = options.out.resolve()
    out.mkdir(parents=True)
    facade, core = framework(options.runtime.resolve())
    caller, sites, targets, rows = prepare(out, options.bit_operations)
    hosts = {name: getattr(options, name).resolve() for name in ("baseline", "prefer", "removed")}
    files = [caller, facade, core, out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    files.extend(path / host for path in hosts.values() for host in ("priority_plain.exe", "bcl_audit_host.exe"))
    if options.recovery:
        files.append(options.recovery.resolve())
    hashes = {path: digest(path) for path in files}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    summary = ["phase\tcase\troute\tmatched\trejected5\tmanaged_events"]
    for phase, binaries in hosts.items():
        folder = out / phase
        folder.mkdir()
        full = "legacy" if phase == "baseline" else "managed"
        absent = "reject" if phase == "removed" else "legacy"
        for label, images, route in (
                ("full", [facade, core], full), ("bare", [], absent), ("core-only", [core], absent),
                ("facade-only", [facade], "legacy" if phase == "baseline" else "reject")):
            summary.append(verify(binaries, label, folder, images, route, caller, sites, targets, rows,
                                  options.bit_operations))
    if options.recovery:
        args = [options.recovery.resolve(), caller, facade, core]
        for name in targets:
            if name.endswith("RawLow"):
                args.extend([name, *sites[name][:2], *map(str, rows[name])])
        proc = subprocess.run(args, capture_output=True, timeout=180)
        (out / "recovery.log").write_bytes(proc.stdout + proc.stderr)
        expected = (b"PASS accepted=312 rejected=648 stale=20" if options.bit_operations
                    else b"PASS accepted=264 rejected=504 stale=16")
        require(proc.returncode == 0 and expected in proc.stdout,
                f"recovery failed, see {out / 'recovery.log'}")
    require(all(digest(p) == h for p, h in hashes.items()), "input changed during execution")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "out", "baseline", "prefer", "removed"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--recovery", type=Path)
    parser.add_argument("--bit-operations", action="store_true")
    run(parser.parse_args())
