"""Signed integer MinMagnitude/MaxMagnitude on Windows x64, .NET 10.0.14.

python -B tests/compat/bcl_audit/int_magnitude_cases.py --runtime FX --out NEW
    --baseline OLD --prefer LINKED --removed FINAL [--recovery C11_EXE]
Use priority_plain.exe and bcl_audit_host.exe in all three host directories.
One C# 14 caller provides the independent answers and metadata. Prefer admits
the eight new roots; removed also drops their old native bindings. Exit 1 on
any discrepancy. The native-width IntPtr controls must remain unchanged.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from rotate_cases import ORACLE
from scalar_cases import framework


# CLI tag, MaxMagnitude, MinMagnitude, IsNegative, nested call offset.
METHODS = {
    "SByte": (4, "06001D66", "06001D68", "06001D5D", 0x2B),
    "Int16": (6, "06001632", "06001634", "06001629", 0x2B),
    "Int32": (8, "060016C4", "060016C6", "060016BB", 0x29),
    "Int64": (10, "06001756", "06001758", "0600174D", 0x2D),
    "IntPtr": (24, "060018A4", "060018A6", None, None),
}


def patterns(owner):
    # Distinguish the two tie directions and the MinValue early returns.
    # In Mixed, Int32.MinValue maps to zero for the two narrow types.
    value = "((long)x << 32)" if owner == "Int64" else "x"
    same = [True] * len(INPUTS)
    different = [False] * len(INPUTS)
    minimum = owner + ".MinValue"
    mixed = [owner in ("SByte", "Int16") or x != -(1 << 31) for x in INPUTS]
    positive = "((x & 31) + 1)"
    yield "Tie", "-" + positive, positive, same
    if owner == "IntPtr":
        return
    yield "Reverse", positive, "-" + positive, same
    yield "Zero", "0", "0", same
    yield "Gap", positive, "-73", different
    yield "FirstMin", minimum, positive, different
    yield "LastMin", positive, minimum, different
    yield "BothMin", minimum, minimum, different
    yield "Mixed", value, "-" + value, mixed


def prepare(out):
    source = ["using System;", "public static class Entry", "{"]
    specs = {}
    for owner, (tag, maximum, minimum, child, offset) in METHODS.items():
        for index, (op, token) in enumerate((("MaxMagnitude", maximum), ("MinMagnitude", minimum))):
            for case, left, right, nested in patterns(owner):
                for suffix, shift in (("Low", ""), ("High", " >> 32")):
                    if shift and owner != "Int64":
                        continue
                    name = owner + op + case + suffix
                    call = f"{owner}.{op}(({owner})({left}), ({owner})({right}))"
                    source.append(f"    public static int {name}(int x) => unchecked((int)({call}{shift}));")
                    legacy = (("100E5", f"0000{0x1F + index:02X}{tag:02X}") if child
                              else ("10057", f"{0x18 + index * 2:08X}"))
                    specs[name] = (owner, op, token, legacy, nested)
    source.append(ORACLE)
    source.extend(f"        Row(nameof({name}), {name});" for name in specs)
    source += ["    }", "}"]
    caller = build(out / "caller", "MagnitudeClient", "\n".join(source),
                   "<OutputType>Exe</OutputType>" + PROJECT)
    ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         capture_output=True, check=True, timeout=120)
    core, *metadata = ref.stderr.decode("utf-8").splitlines()
    require(digest(Path(core)) == CORE, "wrong reference implementation")
    (out / "oracle.tsv").write_bytes(ref.stdout)
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    table = [line.split("\t") for line in ref.stdout.decode("ascii").splitlines()]
    require(len(table) == len(specs) == 82 and
            [row[1] for row in table if len(row) == 7 and row[0] == "Entry"] == list(specs),
            "oracle inventory")
    sites = {name: site for name, *site in (line.split("\t") for line in metadata)}
    require(len(metadata) == len(sites) == 82 and list(sites) == list(specs), "callsite inventory")
    for name, site in sites.items():
        owner, operation, target, _, _ = specs[name]
        tag, _, _, child, offset = METHODS[owner]
        require(len(site) == 7 and site[3:6] == [target, f"System.{owner}::{operation}", "0002" + f"{tag:02X}" * 3],
                "wrong definition " + name)
        if child:
            il = bytes.fromhex(site[6])
            require(il[offset:offset + 5] == b"\x28" + bytes.fromhex(child)[::-1], "wrong child " + name)
    return caller, sites, specs, {n: list(map(int, values)) for _, n, *values in table}


def check_group(hosts, folder, caller, sites, specs, rows, label, images, route):
    observed, dispatch, managed = invoke(hosts, folder, label, images, caller, rows)
    image = digest(caller)
    expected, events = [], []
    for name, values in rows.items():
        owner, _, target, legacy, nested = specs[name]
        _, _, _, child, offset = METHODS[owner]
        action = route if child else "legacy"
        # The baseline IR linker already rejects i32(i32,i32) calls
        # when System.Runtime is loaded without its implementation.
        if action == "legacy-except-i32":
            action = "reject" if owner == "Int32" else "legacy"
        require([observed[name, x] for x in INPUTS] == answers(name, values, action),
                f"{folder}/{label} results {name}")
        if action == "reject":
            continue
        entry = "Entry::" + name
        method, position, operand, _, member = sites[name][:5]
        call = [entry, position, "28", operand, entry, method]
        if action == "legacy":
            reply = [entry, position, *legacy, entry, method]
        else:
            reply = [member, position, "20000", target, entry, method]
            root = [entry, image, method, position, operand, CORE, target, member]
            leaf = [entry, CORE, target, f"IL_{offset:04X}", child, CORE, child, f"System.{owner}::IsNegative"]
            for hit in nested:
                events.append(root + ["enter"])
                if hit:
                    events.extend((leaf + ["enter"], leaf + ["return"]))
                events.append(root + ["return"])
        expected.extend([call, reply] * len(INPUTS))
    require(dispatch == expected, f"{folder}/{label} wrong dispatch")
    require([line.split("\t") for line in managed.read_text().splitlines()] == events,
            f"{folder}/{label} wrong signed tie branch")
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
                ("facade-only", [facade], "legacy-except-i32" if phase == "baseline" else "reject")):
            summary.append(check_group(hosts, folder, caller, sites, specs, rows, label, images, route))
    if options.recovery:
        args = [options.recovery.resolve(), caller, facade, core]
        for name in specs:
            if name.endswith("TieLow"):
                args.extend([name, *sites[name][:2], *map(str, rows[name])])
        proc = subprocess.run(args, capture_output=True, timeout=240)
        (out / "recovery.log").write_bytes(proc.stdout + proc.stderr)
        require(proc.returncode == 0 and b"PASS accepted=192 rejected=288 stale=10" in proc.stdout,
                f"recovery failed, see {out / 'recovery.log'}")
    require(all(digest(p) == h for p, h in hashes.items()), "input changed during run")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "out", "baseline", "prefer", "removed"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--recovery", type=Path)
    run(parser.parse_args())
