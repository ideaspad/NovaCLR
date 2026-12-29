"""Check direct closed Span and ReadOnlySpan getters on both .NET 10.0.14 hosts.

Run from the repository root with Python 3.11+, .NET SDK 10.0.403, Windows x64.
python -B tests/compat/bcl_audit/span_getters.py --hosts HOSTS --runtime FX --out NEW [--before OLD]
Only the reference process supplies expected values and resolves the caller IL.
An optional OLD selects the batch-32 paths. Any discrepancy exits nonzero.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


# A default view of the two GC report fields is deterministic on both VMs.
# Nonempty snapshots are exercised separately in the frozen Priority corpus.
CASES = {
    "Byte": ("Span<byte>", "stackalloc byte[x & 3]"),
    "ReadByte": ("ReadOnlySpan<byte>", "stackalloc byte[x & 3]"),
    "Int": ("Span<int>", "stackalloc int[x & 3]"),
    "ReadInt": ("ReadOnlySpan<int>", "stackalloc int[x & 3]"),
    "ReadUInt": ("ReadOnlySpan<uint>", "[3u, 4u, 0x80000000u]"),
    "Char": ("Span<char>", "new char[x & 3]"),
    "ReadChar": ("ReadOnlySpan<char>", "new char[x & 3]"),
    "Float": ("Span<float>", "new float[x & 3]"),
    "ReadFloat": ("ReadOnlySpan<float>", "new float[x & 3]"),
    "ReadString": ("ReadOnlySpan<string>", "new string[x & 3]"),
    "ReadObject": ("ReadOnlySpan<object>", "new object[x & 3]"),
    "ReadTask": ("ReadOnlySpan<Task>", "new Task[x & 3]"),
    "ReadIntTask": ("ReadOnlySpan<Task<int>>", "new Task<int>[x & 3]"),
    "ReadGeneration": ("ReadOnlySpan<GCGenerationInfo>", "default"),
    "ReadPause": ("ReadOnlySpan<TimeSpan>", "default"),
    "Range": ("Span<Range>", "new Range[x & 3]"),
}
PROPERTIES = ("get_Length", "get_IsEmpty")
TOKENS = {True: ("06001CDA", "06001CDB"), False: ("06001E7A", "06001E7B")}
LEGACY = {
    "Byte": (("10087", "00020000"), ("10087", "00030000")),
    "Int": (("10007", "00000000"), ("10017", "00000000")),
    "Char": (("10094", "00000004"), ("10094", "00000005")),
    "Float": (("10114", "00000002"), ("10114", "00000003")),
    "String": (("100AC", "00000004"), ("100AC", "00000005")),
    "Task": (("100DB", "00000007"), ("100DB", "00000008")),
    "Generation": (("10109", "0000000F"), ("10109", "00000010")),
}
ALIASES = {"Object": "String", "IntTask": "Task", "Pause": "Generation"}


def source():
    head = """
using System;
using System.Threading.Tasks;
using System.Reflection;
using System.Reflection.Emit;

public static class Entry
{
"""
    cases, calls = [], []
    for name, (view, expression) in CASES.items():
        cases.append(f"""
    public static int {name}(int x)
    {{
        {view} s = {expression};
        return s.Length ^ (s.IsEmpty ? ~x : x);
    }}
""")
        calls.append(f"        Row(nameof({name}), {name}, typeof({view}));")
    oracle = r"""
    private static void Row(string name, Converter<int, int> invoke, Type receiver)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, invoke)));
        var method = invoke.Method;
        byte[] il = method.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i < il.Length;)
        {
            int start = i;
            int code = il[i++];
            if (code == 0xfe) code = 0xfe00 | il[i++];
            OpCode op = default;
            foreach (FieldInfo field in typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static))
            {
                if (field.GetValue(null) is OpCode item && (ushort)item.Value == code)
                {
                    op = item;
                    break;
                }
            }
            if (op.Size == 0) throw new Exception(name);
            if (op == OpCodes.Call)
            {
                int raw = BitConverter.ToInt32(il, i);
                var target = method.Module.ResolveMethod(raw);
                if (target.Name is "get_Length" or "get_IsEmpty")
                {
                    if (target.DeclaringType != receiver || target.IsStatic || target.GetParameters().Length != 0)
                        throw new Exception(name);
                    Console.Error.WriteLine($"{name}\t{method.MetadataToken:X8}\tIL_{start:X4}\t{raw:X8}" +
                                            $"\t{target.MetadataToken:X8}\t{target.Name}\t{Convert.ToHexString(il)}");
                }
            }
            i += op.OperandType switch
            {
                OperandType.InlineNone => 0,
                OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
                OperandType.InlineVar => 2,
                OperandType.InlineI8 or OperandType.InlineR => 8,
                OperandType.InlineSwitch => 4 + 4 * BitConverter.ToInt32(il, i),
                _ => 4
            };
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
"""
    return "\n".join([head, *cases, oracle, *calls, "    }", "}"])


def prepare(out):
    caller = build(out / "caller", "SpanGetters", source(), "<OutputType>Exe</OutputType>" + PROJECT)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, timeout=120)
    (out / "reference.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    oracle.check_returncode()
    rows, sites, refs = {}, defaultdict(list), set()
    for line in oracle.stdout.decode("ascii").splitlines():
        owner, name, *values = line.split("\t")
        require(owner == "Entry" and name not in rows and len(values) == len(INPUTS), "wrong oracle row")
        rows[name] = list(map(int, values))
    for line in oracle.stderr.decode("ascii").splitlines():
        name, method, il, raw, target, getter, body = line.split("\t")
        readonly = CASES[name][0].startswith("ReadOnlySpan<")
        n = len(sites[name])
        require(method.startswith("06") and raw.startswith("0A") and raw not in refs and
                n < 2 and getter == PROPERTIES[n] and target == TOKENS[readonly][n], "getter metadata drift")
        refs.add(raw)
        offset = int(il[3:], 16)
        code = bytes.fromhex(body)
        require(code[offset:offset + 5] == b"\x28" + int(raw, 16).to_bytes(4, "little"), "wrong call")
        owner = "System.ReadOnlySpan" if readonly else "System.Span"
        sites[name].append((method, il, raw, target, owner + "\x601::" + getter, code))
    require(list(rows) == list(sites) == list(CASES) and len(refs) == 2 * len(rows), "missing getter")
    return caller, rows, sites


def check(hosts, out, label, images, caller, rows, sites, rejected=None):
    actual, dispatch, trace = invoke(hosts, out, label, images, caller, rows)
    client = digest(caller)
    events = []
    for name, values in rows.items():
        entry = "Entry::" + name
        lines = [line for line in dispatch if line[4] == entry]
        legacy = label in ("before", "no-facade", "absent")
        # The legacy graph lacks UInt32.Length and Range.IsEmpty. Both
        # refusals must leave the output sentinel and trace untouched.
        if label == "no-core" or name == rejected or (legacy and name in ("ReadUInt", "Range")):
            wanted = answers(name, values, "reject")
            if name == rejected:
                wanted = [(sentinel, 3) for sentinel, _ in wanted]
            require([actual[name, x] for x in INPUTS] == wanted and not lines, f"{label}/{name} refusal")
            continue
        require([actual[name, x] for x in INPUTS] == [(v, 0) for v in values], f"{label}/{name} values")
        offsets = {site[1] for site in sites[name]}
        selected = [line for line in lines if line[1] in offsets]
        require(len(selected) == 4 * len(INPUTS), f"{label}/{name} missing dispatch")
        for i in range(len(selected) // 2):
            method, il, raw, token, getter, _ = sites[name][i % 2]
            call, result = selected[2 * i:2 * i + 2]
            require(call == [entry, il, "28", raw, entry, method], f"{label}/{name} caller")
            if legacy and not (label == "before" and name == "ReadByte" and not i % 2):
                key = name.removeprefix("Read")
                operation = LEGACY[ALIASES.get(key, key)][i % 2]
                require(result == [entry, il, *operation, entry, method], f"{label}/{name} prior native path")
                continue
            require(result == [getter, il, "20000", token, entry, method], f"{label}/{name} linked getter")
            frame = [entry, client, method, il, raw, CORE, token, getter]
            events.extend([frame + ["enter"], frame + ["return"]])
    require(trace.read_bytes() == "".join("\t".join(line) + "\n" for line in events).encode("ascii"),
            f"{label} managed trace")
    print("PASS", label, len(actual), "rows", len(events), "managed events", flush=True)


def run(hosts, runtime, out, before):
    images = framework(runtime)
    out.mkdir(parents=True)
    caller, rows, sites = prepare(out)
    if before:
        check(before, out, "before", images, caller, rows, sites)
    check(hosts, out, "full", images, caller, rows, sites)
    check(hosts, out, "no-core", images[:1], caller, rows, sites)
    check(hosts, out, "no-facade", images[1:], caller, rows, sites)
    check(hosts, out, "absent", [], caller, rows, sites)
    original = caller.read_bytes()
    # Change the closed MemberRef only. The generated value, its address,
    # parameter count and return type all remain byte-for-byte identical.
    for name, other, prop in (("Int", "ReadInt", 0), ("ReadString", "ReadObject", 1),
                              ("ReadTask", "ReadIntTask", 0), ("ReadPause", "ReadGeneration", 1),
                              ("ReadInt", "ReadUInt", 1)):
        _, il, _, _, _, body = sites[name][prop]
        offset = int(il[3:], 16) + 1
        raw = int(sites[other][prop][2], 16).to_bytes(4, "little")
        require(original.count(body) == 1, f"{name} nonunique IL")
        mutated = out / (name + ".dll")
        mutated.write_bytes(original.replace(body, body[:offset] + raw + body[offset + 4:]))
        check(hosts, out, "cross-" + name, images, mutated, {name: rows[name], "Byte": rows["Byte"]}, sites, name)
    check(hosts, out, "restored", images[::-1], caller, rows, sites)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("hosts", "runtime", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    args = parser.parse_args()
    run(args.hosts, args.runtime, args.out, args.before)
