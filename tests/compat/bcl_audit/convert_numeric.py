"""Run compiled calls to the numeric Convert overloads on both NovaCLR hosts.

Run from the repository root with --plain EXE --audit EXE --out NEW.
Use --casts for the six invalid conversions through IConvertible.
Use --checked for the overloads with nested calls and overflow paths.
--edges repeats those with values around the representable range.
--baseline checks the old primitive service for the straight-line group.
The pinned SDK produces the oracle, IL offsets, exact overloaded targets
and fault expectations independently of the two NovaCLR runs.
"""
import argparse
from collections import defaultdict
from contextlib import ExitStack
import hashlib
from pathlib import Path
import shutil
import subprocess

from scalar_leaf import RUNTIME, build, rows
from sum_il import PATCH, check_files
from priority_joint import Image, Replay, check
from linked_events import LinkedFrame
from priority_virtual_calls import verifies_slot


PROGRAM = "ConvertNumeric"
SOURCES = {
    "Boolean": "Boolean SByte Byte Int16 UInt16 Int32 UInt32 Int64 UInt64 Single Double",
    "Char": "Char Byte UInt16",
    "SByte": "Boolean SByte",
    "Byte": "Boolean Byte",
    "Int16": "Boolean SByte Byte Int16",
    "UInt16": "Boolean Char Byte UInt16",
    "Int32": "Boolean Char SByte Byte Int16 UInt16 Int32",
    "UInt32": "Boolean Char Byte UInt16 UInt32",
    "Int64": "Boolean Char SByte Byte Int16 UInt16 Int32 UInt32 Int64",
    "UInt64": "Boolean Char Byte UInt16 UInt32 UInt64",
    "Single": "SByte Byte Int16 UInt16 Int32 UInt32 Int64 UInt64 Single Double Boolean",
    "Double": "SByte Byte Int16 UInt16 Int32 UInt32 Int64 UInt64 Single Double Boolean",
}
TAGS = {name: tag for tag, name in enumerate(SOURCES, 2)}
INPUTS = {
    "Boolean": "x != 0",
    "Int32": "(int)(x / 1.25)",
    "Int64": "((long)x << 32) | (uint)(x >> 1)",
    "UInt64": "((ulong)(uint)x << 32) | (uint)(x >> 1)",
    "Single": "x == -1 ? float.NaN : x == int.MinValue ? float.NegativeInfinity : x * -1.25f",
    "Double": "x == -1 ? double.NaN : x == int.MinValue ? double.PositiveInfinity : x * -1.125d",
}
OUTPUTS = {
    "Boolean": "return value ? 1 : 0;",
    "Int64": "return (int)(value ^ (value >> 17) ^ (value >> 32));",
    "UInt64": "return (int)(value ^ (value >> 17) ^ (value >> 32));",
    "Single": "return BitConverter.SingleToInt32Bits(value);",
    "Double": "long bits = BitConverter.DoubleToInt64Bits(value); return (int)(bits ^ (bits >> 32));",
}


LIMITS = {
    "Char": (0, 65535), "SByte": (-128, 127), "Byte": (0, 255),
    "Int16": (-32768, 32767), "UInt16": (0, 65535),
    "Int32": (-(2**31), 2**31 - 1), "UInt32": (0, 2**32 - 1),
    "Int64": (-(2**63), 2**63 - 1), "UInt64": (0, 2**64 - 1),
}
SERVICES = {
    "06001F56": "System.SR::GetResourceString",
    "06001F58": "System.SR::Format",
    "060018C0": "System.InvalidCastException::.ctor",
    "06001C30": "System.OverflowException::.ctor",
    "06008369": "System.Runtime.CompilerServices.Unsafe::BitCast",
    "06004F37": "System.Runtime.Intrinsics.Vector128::get_IsHardwareAccelerated",
}


# The 10.0.14 overloads box a single primitive and call an explicit implementation.
# Match each site to its concrete target using the metadata of this runtime.
CASTS = {
    "CharToBoolean": ("06000F05", "06001593", "06000E48"),
    "BooleanToChar": ("06000F15", "06001594", "06000D67"),
    "SingleToChar": ("06000F21", "06001594", "06001DBA"),
    "DoubleToChar": ("06000F22", "06001594", "06001232"),
    "CharToSingle": ("06000FB9", "0600159D", "06000E52"),
    "CharToDouble": ("06000FCC", "0600159E", "06000E53"),
}


def cast_sites(core):
    interfaces = {core.row(9, n + 1) for n in range(core.counts[9])}
    implementations = {core.row(25, n + 1) for n in range(core.counts[25])}
    sites = {}
    for name, (caller, slot, target) in CASTS.items():
        src, dst = name.split("To")
        method = core.method(target)
        code, _ = core.site(caller, "IL_0007", slot)
        check(code.startswith("6f") and core.method(caller).full_name == "System.Convert::To" + dst,
              "wrong conversion call site")
        check(core.method(slot).full_name == "System.IConvertible::To" + dst and
              method.full_name == f"System.{src}::System.IConvertible.To{dst}" and
              verifies_slot(core, slot, target, interfaces, implementations) == "MethodImpl",
              "wrong conversion implementation")
        sites[caller] = (core.sha, caller, "IL_0007", slot, core.sha, target, method.full_name)
    return sites


def check_cast(node, sites):
    check(node.outcome == "unwind" and len(node.children) == 1, "expected a failed interface call")
    child = node.children[0]
    check(isinstance(child, LinkedFrame) and child.outcome == "unwind" and
          child.row[1:] == sites[node.row[6]], "wrong explicit implementation")
    expected = [("enter", child.row[6]), ("enter", "06002227"), ("service", "06001F56"),
                ("return", "06002227"), ("service", "06001F58"), ("service", "060018C0"),
                ("throw", child.row[6]), ("unwind", child.row[6])]
    check([(item.event, item.row[6]) for item in child.events()] == expected, "wrong cast fault path")


def methods(group):
    for dst, kinds in SOURCES.items():
        for src, tag in TAGS.items():
            if group == "casts":
                if src + "To" + dst not in CASTS:
                    continue
            elif group:
                if not (3 <= tag <= 13 and dst in LIMITS and (dst != "Char" or tag <= 11)):
                    continue
                if src in kinds.split():
                    continue
            elif src not in kinds.split():
                continue
            yield src + "To" + dst, src, dst


def edge_input(src, dst):
    lo, hi = LIMITS[dst]
    if src in LIMITS:
        a, b = LIMITS[src]
        # Include a failing side for both signed-to-unsigned and narrowing.
        values = [lo - 1, lo, hi, hi + 1, -1 if lo == 0 else hi - 1]
        literals = [str(min(b, max(a, n))) for n in values]
    else:
        literals = ["1.5", "2.5", "-0.5", str(lo - 1) + ".0", str(hi + 1) + ".0"]
    result = " : ".join(f"x == {x} ? ({src})({literal})" for x, literal in
                        zip(["0", "1", "-1", "int.MinValue"], literals[:4], strict=True))
    return result + f" : ({src})({literals[-1]})"


def program(group, edges):
    code = ["using System;", "using System.IO;", "using System.Reflection;",
            "using System.Reflection.Emit;", "public static class ConvertNumeric", "{"]
    calls = []
    for name, src, dst in methods(group):
        arg = edge_input(src, dst) if edges else INPUTS.get(src, f"({src})x")
        result = OUTPUTS.get(dst, "return (int)value;")
        body = f"var value = Convert.To{dst}({arg}); {result}"
        if group:
            body = ("try { " + body + " } catch (OverflowException ex) "
                    "{ return int.MinValue + ex.Message.Length; }")
        code.append(f"    public static int {name}(int x) {{ unchecked {{ {body} }} }}")
        calls.append(f"        Check({name}, typeof({src}), typeof({dst}), x => unchecked({arg}));")
    code.append(r'''
    static void Check(Func<int, int> method, Type from, Type to, Func<int, object> argument)
    {
        var info = method.Method;
        var target = typeof(Convert).GetMethod("To" + to.Name, new[] { from });
        if (target == null || target.ReturnType != to) throw new InvalidOperationException(info.Name);
        var body = info.GetMethodBody().GetILAsByteArray();
        int offset = -1, member = 0;
        var codes = new System.Collections.Generic.Dictionary<ushort, System.Reflection.Emit.OpCode>();
        foreach (var field in typeof(System.Reflection.Emit.OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static))
        {
            var code = (System.Reflection.Emit.OpCode)field.GetValue(null);
            codes[(ushort)code.Value] = code;
        }
        for (int i = 0; i < body.Length;)
        {
            int start = i;
            ushort opcode = body[i++];
            if (opcode == 0xfe) opcode = (ushort)(0xfe00 | body[i++]);
            var op = codes[opcode];
            int size = op.OperandType switch
            {
                OperandType.InlineNone => 0,
                OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
                OperandType.InlineVar => 2,
                OperandType.InlineR or OperandType.InlineI8 => 8,
                OperandType.InlineSwitch => 4 + BitConverter.ToInt32(body, i) * 4,
                _ => 4
            };
            if (opcode == 0x28)
            {
                int token = BitConverter.ToInt32(body, i);
                if (info.Module.ResolveMethod(token) == target)
                {
                    if (offset != -1 || token >> 24 != 10) throw new InvalidOperationException("wrong call");
                    offset = start;
                    member = token;
                }
            }
            i += size;
        }
        if (offset < 0) throw new InvalidOperationException("missing call");
        var outcomes = new System.Text.StringBuilder();
        foreach (var input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
        {
            try
            {
                target.Invoke(null, new[] { argument(input) });
                outcomes.Append('R');
            }
            catch (TargetInvocationException ex) when (ex.InnerException is OverflowException)
            {
                outcomes.Append('X');
            }
        }
        File.AppendAllText("sites.tsv",
            $"{info.Name}\t{info.MetadataToken:X8}\tIL_{offset:X4}\t{member:X8}\t{target.MetadataToken:X8}\t{outcomes}\n");
        Console.WriteLine($"ConvertNumeric\t{info.Name}\t{method(0)}\t{method(1)}\t{method(-1)}" +
            $"\t{method(int.MinValue)}\t{method(int.MaxValue)}");
    }

    public static void Main()
    {''')
    source = "\n".join([*code, *calls, "    }", "}", ""])
    if group == "casts":
        source = source.replace("OverflowException", "InvalidCastException")
    return source


def expected_roots(data, out, app, core, group, baseline):
    traces = defaultdict(list)
    for row in rows(out / "dispatch.tsv"):
        traces[row[4], row[1]].append(row)
    expected = []
    sites = rows(data / "sites.tsv")
    for (name, src, dst), site in zip(methods(group), sites, strict=True):
        caller, source, il, member, token, outcomes = site
        entry = PROGRAM + "::" + name
        target = "System.Convert::To" + dst
        check(caller == name and len(outcomes) == 5 and set(outcomes) <= {"R", "X"}, "wrong oracle")
        if group == "casts":
            check(outcomes == "XXXXX" and CASTS[name][0] == token, "wrong cast oracle")
        stream = traces[entry, il]
        check(len(stream) == 10, f"wrong event count {entry}")
        for i, outcome in enumerate(outcomes):
            check(stream[2 * i] == [entry, il, "28", member, entry, source], f"wrong call {entry}")
            event = stream[2 * i + 1]
            # The existing Int32 identity uses the eight-column scalar IR row.
            scalar = src == dst == "Int32"
            if baseline and not scalar:
                key = f"{TAGS[dst] * 256 + TAGS[src]:08X}"
                check(event == [entry, il, "100B7", key, entry, source], f"wrong service {event}")
                continue
            op = "20000" if outcome == "R" else "20001"
            check(event == [target, il, op, token, entry, source], f"wrong target {event}")
            root = (entry, app, source, il, member, core, token, target)
            expected.append((root, "legacy" if scalar else "return" if outcome == "R" else "unwind"))
    return expected


def verify(data, out, runtime, group, baseline):
    dll = data / (PROGRAM + ".dll")
    app = hashlib.sha256(dll.read_bytes()).hexdigest()
    core = RUNTIME["System.Private.CoreLib.dll"]
    expected = expected_roots(data, out, app, core, group, baseline)
    actual = []
    throws = 0
    with ExitStack() as stack:
        images = {}
        for path, stamp in ((dll, app), (runtime / "System.Private.CoreLib.dll", core)):
            images[stamp] = Image(path, stamp)
            stack.callback(images[stamp].close)
        sites = cast_sites(images[core]) if group == "casts" else {}
        replay = Replay(images[app], images, virtual_calls=sites.values())
        stream = stack.enter_context((out / "managed.tsv").open("rb"))
        for node, _ in replay.parsed(stream):
            if not isinstance(node, LinkedFrame):
                replay.classify(node, "legacy", False)
                check(node[7] == "System.Convert::ToInt32", "unexpected scalar IR target")
                actual.append((node, "legacy"))
                continue
            faults = 0
            for item in node.events():
                row = item.row
                check(row[5] == core, "wrong implementation image")
                replay.classify(row, item.event, True)
                if item.event == "service":
                    check(SERVICES.get(row[6]) == row[7], f"unrecognized service {row}")
                if item.event == "throw":
                    body = images[core].method(row[6]).code
                    opcodes = (0x7A,) if sites else (0x7A, 0xB9, 0xBA)
                    check(body[int(row[3][3:], 16)] in opcodes, "wrong fault site")
                    faults += 1
            if node.row[7].startswith("System.Convert::"):
                check(faults == int(node.outcome == "unwind"), "wrong number of faults")
                if sites:
                    check_cast(node, sites)
                throws += faults
                actual.append((node.row, node.outcome))
            else:
                check(node.row[7] in ("System.String::get_Length", "System.BitConverter::SingleToInt32Bits",
                                      "System.BitConverter::DoubleToInt64Bits"), "unexpected projection")
    check(actual == expected, f"managed trace mismatch {len(actual)} vs {len(expected)}")
    total = len(list(methods(group)))
    check(total == (6 if sites else 63 if group else 75), "changed overload set")
    if sites:
        check(throws == 30, "missing invalid cast exceptions")
    elif group:
        check(throws > 0, "missing overflow arm")
    print(f"PASS {PROGRAM}, {total} overloads, {total * 5} inputs, "
          f"{len(actual)} original Convert calls, {throws} exceptions")



def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--replay", type=Path)
    parser.add_argument("--baseline", action="store_true")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--casts", action="store_true")
    modes.add_argument("--checked", action="store_true")
    modes.add_argument("--edges", action="store_true")
    args = parser.parse_args()
    group = "casts" if args.casts else "range" if args.checked or args.edges else None
    if group and args.baseline:
        parser.error("--baseline is for the straight-line calls")
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, RUNTIME)
    out = args.out.resolve()
    out.mkdir(parents=True)
    data = args.replay.resolve() if args.replay else out
    if not args.replay:
        build(dotnet, data, PROGRAM, program(group, args.edges))
    if (data / (PROGRAM + ".cs")).read_text(encoding="ascii") != program(group, args.edges):
        raise ValueError("stale source")
    oracle = data / "oracle.tsv"
    tests = rows(oracle)
    if [r[:2] for r in tests] != [[PROGRAM, name] for name, _, _ in methods(group)] or any(len(r) != 7 for r in tests):
        raise ValueError("incomplete oracle")
    for label, host in (("audit", args.audit), ("plain", args.plain)):
        traces = [out / "dispatch.tsv", out / "managed.tsv"] if label == "audit" else []
        proc = subprocess.run([host.resolve(), "--load", runtime / "System.Runtime.dll",
                               "--load", runtime / "System.Private.CoreLib.dll",
                               data / (PROGRAM + ".dll"), oracle, *traces],
                              capture_output=True, timeout=180)
        (out / (label + ".log")).write_bytes(proc.stdout + proc.stderr)
        summary = f"methods={len(tests)} rows={len(tests) * 5} exceptions=0"
        if proc.returncode or summary.encode() not in proc.stdout:
            raise ValueError(f"{label} differential failed")
    verify(data, out, runtime, group, args.baseline)


if __name__ == "__main__":
    main()
