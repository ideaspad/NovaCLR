"""Run the eight CoreLib native-integer conversion MemberRefs on Windows x64.

python -B native_conversion_leaf.py --hosts HOSTS --runtime FX --out NEW
Both hosts report status 6 for the same seven unchecked-caller inputs for
which the public op_Explicit itself performs a checked narrowing conversion.
"""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess

from scalar_leaf import PATCH, RUNTIME, build, check_files, rows


INPUTS = (0, 1, -1, -2147483648, 2147483647)
# Method name, call offset, CoreLib MethodDef, signature and IL, .NET 10.0.14.
SITES = (
    ("Int32ToIntPtr", 1, "06001839", "00011808", "02D32A"),
    ("IntPtrToInt32", 9, "0600183D", "00010818", "02B72A"),
    ("Int64ToIntPtr", 8, "0600183A", "0001180A", "02D42A"),
    ("IntPtrToInt64", 9, "0600183E", "00010A18", "026A2A"),
    ("UInt32ToUIntPtr", 1, "060029C5", "00011909", "02E02A"),
    ("UIntPtrToUInt32", 9, "060029C9", "00010919", "02882A"),
    ("UInt64ToUIntPtr", 8, "060029C6", "0001190B", "028B2A"),
    ("UIntPtrToUInt64", 9, "060029CA", "00010B19", "026E2A"),
)


def check_reference(out):
    sites = []
    for i, (name, offset, token, signature, body) in enumerate(SITES, 1):
        owner = "System." + ("UIntPtr" if name.startswith("U") else "IntPtr")
        sites.append([name, f"06{i:06X}", f"IL_{offset:04X}", f"0A{i:06X}", token,
                      owner + "::op_Explicit", signature, body])
    if rows(out / "sites.tsv") != sites:
        raise ValueError("wrong conversion overload, caller, signature or CoreLib body")
    oracle = rows(out / "oracle.tsv")
    if ([r[:2] for r in oracle] != [["NativeConversions", s[0]] for s in sites]
            or any(len(r) != 2 + len(INPUTS) for r in oracle)):
        raise ValueError("incomplete .NET results")
    faults = {(name, x) for name in ("IntPtrToInt32", "UIntPtrToUInt32")
              for x in INPUTS if x and not (x == -1 and name == "IntPtrToInt32")}
    if rows(out / "faults.tsv") != [[s[0], str(x), "System.OverflowException"]
                                   for s in sites for x in INPUTS if (s[0], x) in faults]:
        raise ValueError("reference overflow set differs")
    return sites, faults


def check_trace(dll, out, sites, faults):
    app = hashlib.sha256(dll.read_bytes()).hexdigest()
    core = RUNTIME["System.Private.CoreLib.dll"]
    dispatch = []
    managed = []
    for name, caller, site, member, target, owner, _, _ in sites:
        entry = dll.stem + "::" + name
        frame = [entry, app, caller, site, member, core, target, owner]
        for x in INPUTS:
            fault = (name, x) in faults
            dispatch.append([entry, site, "28", member, entry, caller])
            dispatch.append([owner, site, "20001" if fault else "20000", target, entry, caller])
            managed.append([*frame, "enter"])
            if fault:
                managed.append([entry, core, target, "IL_0001", "00000000", core, target, owner, "throw"])
            managed.append([*frame, "unwind" if fault else "return"])
    if rows(out / "dispatch.tsv") != dispatch or rows(out / "managed.tsv") != managed:
        raise ValueError(f"unexpected dispatch or managed frame sequence in {out}")


def run_order(hosts, libraries, dll, out, sites, faults):
    out.mkdir()
    stdout, stderr = [], []
    for name, caller, site, _, target, owner, _, _ in sites:
        entry = dll.stem + "::" + name
        failed = False
        for x in INPUTS:
            if (name, x) not in faults:
                continue
            failed = True
            stderr.extend([
                f"{entry} input={x} expected=0 actual=-2147483648 status=6",
                f"  invoke: 0x{caller} {site}: System.OverflowException "
                f"[{dll.name}!{dll.stem}.{name}] origin=0x{target} IL_0001 "
                f"[System.Private.CoreLib.dll!{owner.replace('::', '.')}]",
            ])
        if not failed:
            stdout.append(f"PASS {entry} 5")
    stdout.append("NovaCLR priority methods=8 rows=40 exceptions=7")
    loads = [arg for lib in libraries for arg in ("--load", lib)]
    for host in ("priority_plain", "bcl_audit_host"):
        traces = [] if host == "priority_plain" else [out / "dispatch.tsv", out / "managed.tsv"]
        proc = subprocess.run([hosts / (host + ".exe"), *loads, dll, dll.parent / "oracle.tsv", *traces],
                              capture_output=True, timeout=90)
        (out / (host + ".log")).write_bytes(proc.stdout + proc.stderr)
        if (proc.returncode != 1 or proc.stdout.decode().splitlines() != stdout
                or proc.stderr.decode().splitlines() != stderr):
            raise ValueError(f"wrong results, overflow origins or output sentinel in {out / host}")
    check_trace(dll, out, sites, faults)
    print(out.name, "PASS both hosts, 40 original calls, 33 returns, 7 checked overflows")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    runtime = args.runtime.resolve(strict=True)
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    reference = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(reference, RUNTIME)
    check_files(runtime, RUNTIME)
    out = args.out.resolve()
    out.mkdir(parents=True)
    build(dotnet, out, "EmitNativeConversions")
    sites, faults = check_reference(out)
    libs = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll"]
    for label, images in (("forward", libs), ("reverse", libs[::-1])):
        run_order(args.hosts.resolve(), images, out / "NativeConversions.dll", out / label, sites, faults)


if __name__ == "__main__":
    main()
