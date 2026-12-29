"""Audit signed Log2, TrailingZeroCount and PopCount on .NET 10.0.14 x64.

python -B tests/compat/bcl_audit/integer_bit_paths.py --hosts BIN --out NEW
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
from unsigned_log2 import BITS, ISA, reject, trace as positive_log


# CLI owner, tag, width and MethodDefs in the locked CoreLib.
TYPES = (
    ("SByte", 4, 8, 0x1D28, 0x1D25, 0x1D31),
    ("Byte", 5, 8, 0x0DAA, 0x0DA7, None),
    ("Int16", 6, 16, 0x15F4, 0x15F1, 0x15FD),
    ("UInt16", 7, 16, 0x277B, 0x2778, None),
    ("Int32", 8, 32, 0x1686, 0x1683, 0x168F),
    ("UInt32", 9, 32, 0x280C, 0x2809, None),
    ("Int64", 10, 64, 0x1718, 0x1715, 0x1721),
    ("UInt64", 11, 64, 0x289D, 0x289A, None),
    ("IntPtr", 24, 64, 0x1868, 0x1865, 0x1871),
    ("UIntPtr", 25, 64, 0x29F4, 0x29F1, None),
)
TRAIL = {8: "06002D00", 9: "06002D01", 10: "06002D02", 11: "06002D03", 24: "06002D04", 25: "06002D05"}
POP = {9: "06002CFD", 11: "06002CFE", 25: "06002CFF"}


def cases():
    for owner, tag, width, trail, pop, log in TYPES:
        for op, rid in (("TrailingZeroCount", trail), ("PopCount", pop), ("Log2", log)):
            if rid is None:
                continue
            expression = f"unchecked((int){owner}.{op}(({owner})x))"
            if op == "Log2" and tag != 8:
                prefix = f"try {{ return {expression}; }} catch (ArgumentOutOfRangeException e) "
                for detail, error in (("Param", "-e.ParamName.Length"), ("Message", "-e.Message.Length"),
                                      ("Code", "e.HResult")):
                    yield (detail + owner, prefix + "{ return " + error + "; }", width, f"0600{rid:04X}",
                           f"System.{owner}::{op}", f"0001{tag:02X}{tag:02X}")
                continue
            if op == "Log2":
                expression = "Int32.Log2(x & int.MaxValue)"
            name = op + owner + ("IR" if tag == 8 else "")
            yield (name, f"return {expression};", width, f"0600{rid:04X}", f"System.{owner}::{op}",
                   f"0001{tag:02X}{tag:02X}")
        for op, targets in (("TrailingZeroCount", TRAIL), ("PopCount", POP)):
            if tag in targets:
                name = op + "Bits" + owner + ("IR" if tag == 9 else "")
                yield (name, f"return unchecked({BITS}.{op}(({owner})x));", width, targets[tag],
                       f"{BITS}::{op}", f"000108{tag:02X}")
    for shift in range(1, 65, 3):
        yield (f"Shift{shift}", f"return {BITS}.TrailingZeroCount(1UL << (x + {shift}));", 64,
               TRAIL[11], f"{BITS}::TrailingZeroCount", "0001080B")


VIRTUAL_SITES = r"""
    static void CatchSites()
    {
        foreach (var method in typeof(Entry).GetMethods(System.Reflection.BindingFlags.Public |
                                                        System.Reflection.BindingFlags.Static))
        {
            if (method.Name == "Main") continue;
            var il = method.GetMethodBody().GetILAsByteArray();
            for (int i = 0; i + 4 < il.Length; ++i)
            {
                if (il[i] != 0x6f || il[i + 4] != 0x0a) continue;
                int raw = BitConverter.ToInt32(il, i + 1);
                var target = method.Module.ResolveMethod(raw);
                Console.Error.WriteLine($"!{method.Name}\tIL_{i:X4}\t{raw:X8}\t{target.MetadataToken:X8}\t{target.Name}");
            }
        }
    }
"""


def reference(dotnet, out):
    source = ["using System;", "public static class Entry", "{"]
    specs = {}
    for name, code, width, token, method, sig in cases():
        source.append(f"    public static int {name}(int x) {{ {code} }}")
        specs[name] = token, method, sig, width
    source.extend([VIRTUAL_SITES, ORACLE])
    source.extend(f"        Row(nameof({name}), {name});" for name in specs)
    source.extend(["        CatchSites();", "    }", "}"])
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
    virtual = {}
    for line in calls:
        if line.startswith("!"):
            name, *site = line[1:].split("\t")
            virtual.setdefault(name, []).append(site)
    calls = [line for line in calls if not line.startswith("!")]
    require(len(virtual) == 12 and sum(map(len, virtual.values())) == 20, "catch site inventory")
    sites = {n: rest for n, *rest in (line.split("\t") for line in calls)}
    rows = [line.split("\t") for line in result.stdout.decode("ascii").splitlines()]
    require(len(calls) == len(sites) == len(specs) == len(rows) == 64, "incomplete inventory")
    require(list(sites) == list(specs) == [r[1] for r in rows if len(r) == 7 and r[0] == "Entry"], "row order")
    for name, site in sites.items():
        require(len(site) == 7 and tuple(site[3:6]) == specs[name][:3] and site[6], "wrong definition " + name)
    values = {n: list(map(int, row)) for _, n, *row in rows}
    require({v for n, row in values.items() if n.startswith("Shift") for v in row} == set(range(64)),
            "incomplete bit positions")
    return caller, specs, sites, values, virtual


def trace(root, tag, width, answer):
    entry = root[0]
    op = root[7].split("::")[1]
    if op == "Log2" and answer >= 0:
        # The signed wrapper branches over ThrowHelper before calling the
        # same unsigned implementation selected in unsigned_log2.
        output = positive_log(root, tag, width, answer)
        for event in output:
            if event[2] == root[6]:
                event[3] = "IL_000B"
        return output
    output, stack = [], []

    def site(offset, rid, name, operand=None):
        return [entry, CORE, stack[-1][6], f"IL_{offset:04X}", operand or rid, CORE, rid, name]

    def enter(frame):
        stack.append(frame)
        output.append(frame + ["enter"])

    def leave(action="return"):
        output.append(stack.pop() + [action])

    def service(offset, rid, name, operand=None):
        output.append(site(offset, rid, name, operand) + ["service"])

    enter(root)
    if op == "Log2":
        helper = "System.ThrowHelper::"
        throw = helper + "ThrowValueArgumentOutOfRange_NeedNonNegNumException"
        enter(site(4 if width < 32 else 5, "06002456", throw))
        enter(site(3, "060024B3", helper + "GetArgumentOutOfRangeException"))
        enter(site(1, "060024BD", helper + "GetArgumentName"))
        leave()
        enter(site(7, "060024BE", helper + "GetResourceString"))
        enter(site(0x199, "06002163", "System.SR::get_ArgumentOutOfRange_NeedNonNegNum"))
        service(5, "06001F56", "System.SR::GetResourceString")
        leave()
        leave()
        service(12, "06000CA0", "System.ArgumentOutOfRangeException::.ctor")
        leave()
        output.append(site(8, "06002456", throw, "00000000") + ["throw"])
        leave("unwind")
        leave("unwind")
        return output

    name = BITS + "::" + op
    if op == "PopCount":
        if root[7] != name:
            target = POP[9 if width <= 32 else 25 if tag >= 24 else 11]
            enter(site(2 if tag in (4, 6) else 1, target, name))
        if stack[-1][6] == POP[25]:
            enter(site(2, POP[11], name))
        wide = width == 64
        service(0, "06007843" if wide else "06007841", ISA + ("Popcnt+X64" if wide else "Popcnt") +
                "::get_IsSupported")
        enter(site(0x13 if wide else 0x12, "06002D15" if wide else "06002D14",
                   BITS + "::<PopCount>g__SoftwareFallback|" + ("23_0" if wide else "22_0")))
    else:
        if root[7] != name:
            enter(site(4 if width < 32 else 1, TRAIL[8 if width < 32 else tag], name))
        if stack[-1][6] in (TRAIL[24], TRAIL[25]):
            enter(site(2, TRAIL[11], name))
        elif stack[-1][6] in (TRAIL[8], TRAIL[10]):
            enter(site(1, TRAIL[9 if width <= 32 else 11], name))
        if stack[-1][6] == TRAIL[11]:
            service(0, "060077F0", ISA + "Bmi1+X64::get_IsSupported")
            service(0x15, "06006C1E", ISA + "X86Base+X64::get_IsSupported")
            enter(site(0x37 if answer >= 32 else 0x3F, TRAIL[9], name))
        service(0, "060077E8", ISA + "Bmi1::get_IsSupported")
        if answer != width:
            service(0x1A, "06006C15", ISA + "X86Base::get_IsSupported")
            enter(site(0x28, "06002CEA", BITS + "::get_TrailingZeroCountDeBruijn"))
            leave()
            enter(site(0x2D, "06007BAF", "System.Runtime.InteropServices.MemoryMarshal::GetReference", "2B00015A"))
            leave()
            service(0x40, "0600837C", "System.Runtime.CompilerServices.Unsafe::AddByteOffset", "2B0000A4")
    while stack:
        leave()
    return output


def check_trace(label, expected, actual):
    if expected != actual:
        i = next((i for i, (a, b) in enumerate(zip(actual, expected)) if a != b), min(len(actual), len(expected)))
        raise ValueError(f"{label} event {i}, got {actual[i:i+1]}, expected {expected[i:i+1]}")


def audit(hosts, out, caller, specs, sites, values, virtual, images):
    observed, dispatch, managed = invoke(hosts, out, "full", images, caller, values)
    image = digest(caller)
    expected, events = [], []
    roots = 0
    for name, row in values.items():
        require([observed[name, x] for x in INPUTS] == answers(name, row, "managed"), name + " results")
        if name.endswith("IR"):
            continue
        method, offset, operand = sites[name][:3]
        token, member, sig, width = specs[name]
        entry = "Entry::" + name
        for answer in row:
            roots += 1
            negative = answer < 0
            expected.extend([[entry, offset, "28", operand, entry, method],
                             [member, offset, "20001" if negative else "20000", token, entry, method]])
            frame = [entry, image, method, offset, operand, CORE, token, member]
            events.extend(trace(frame, int(sig[-2:], 16), width, answer))
            if negative:
                require(member.endswith("::Log2"), name + " unexpected failure")
                for il, raw, resolved, getter in virtual[name]:
                    expected.append([entry, il, "6F", raw, entry, method])
                    if getter == "get_Length":
                        require(resolved == "060009E2", name + " string length definition")
                        text = "System.String::get_Length"
                        expected.append([text, il, "20000", resolved, entry, method])
                        frame = [entry, image, method, il, raw, CORE, resolved, text]
                        events.extend([frame + ["enter"], frame + ["return"]])
                    else:
                        code, value = {"get_ParamName": ("10089", "0000000A"),
                                       "get_Message": ("10048", "00000000"),
                                       "get_HResult": ("1004A", "00000000")}[getter]
                        expected.append([entry, il, code, value, entry, method])
    check_trace("dispatch", expected, dispatch)
    check_trace("managed", events, [line.split("\t") for line in managed.read_text().splitlines()])
    print(f"PASS {len(observed)} rows, {roots} bit-operation roots, "
          f"{sum(r[-1]=='enter' for r in events)} managed calls, "
          f"{sum(r[-1]=='service' for r in events)} services, "
          f"{sum(r[-1]=='throw' for r in events)} throws, {sum(r[-1]=='unwind' for r in events)} unwinds")


def guards(hosts, out, caller, facade, core, sites, values):
    original = core.read_bytes()
    narrow = bytes.fromhex(sites["TrailingZeroCountBitsUInt32IR"][-1])
    wide = bytes.fromhex(sites["TrailingZeroCountBitsUInt64"][-1])
    pop = bytes.fromhex(sites["PopCountBitsUInt64"][-1])
    getter = bytes.fromhex("7F6B2500041F20735600000A2A")
    helper = bytes.fromhex("1D1F0D28B32400067A")
    require(narrow[0x40:0x45] == bytes.fromhex("28A400002B"), "unexpected AddByteOffset call")
    trailing = ("TrailingZeroCountByte", "TrailingZeroCountUInt64")
    signed = ("ParamInt16", "MessageIntPtr")
    reject(hosts, out, "missing-implementation", caller, [facade], {n: values[n] for n in trailing + signed})
    for label, source, replacement, names, status in (
            ("inverse-bmi", narrow, changed(narrow, "inverted"), trailing, 5),
            ("side-entry", narrow, changed(narrow, "entry"), trailing, 5),
            ("inverse-bmi64", wide, changed(wide, "inverted"), ("TrailingZeroCountIntPtr",), 5),
            ("inverse-popcnt", pop, changed(pop, "inverted"), ("PopCountInt64",), 5),
            ("short-table", getter, getter[:6] + b"\x1F" + getter[7:], trailing, 3),
            ("wrong-load", getter, b"\x7E" + getter[1:], trailing, 5),
            ("wrong-offset", narrow, narrow[:0x41] + bytes.fromhex("B304002B") + narrow[0x45:], trailing, 5),
            ("wrong-helper", helper, helper[:4] + bytes.fromhex("56240006") + helper[8:], signed, 3)):
        require(len(source) == len(replacement) and original.count(source) == 1, label + " source drift")
        with TemporaryDirectory(dir=out) as folder:
            variant = Path(folder) / core.name
            variant.write_bytes(original.replace(source, replacement))
            reject(hosts, out, label, caller, [facade, variant], {n: values[n] for n in names}, status)
    require(digest(core) == CORE, "changed original image")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    hosts, out = args.hosts.resolve(), args.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    facade, core = framework(dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH)
    caller, specs, sites, values, virtual = reference(dotnet, out)
    controls = {n: row for n, row in values.items() if n.endswith("IR")}
    observed, dispatch, managed = invoke(hosts, out, "bare", [], caller, controls)
    require(not dispatch and not managed.stat().st_size, "unregistered execution trace")
    for name, row in controls.items():
        require([observed[name, x] for x in INPUTS] == answers(name, row, "legacy"), "IR control")
    audit(hosts, out, caller, specs, sites, values, virtual, [facade, core])
    guards(hosts, out, caller, facade, core, sites, values)
    print("PASS two hosts, 25 unregistered controls, 90 pre-execution rejections")


if __name__ == "__main__":
    main()
