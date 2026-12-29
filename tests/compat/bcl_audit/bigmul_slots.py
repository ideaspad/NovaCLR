"""Exercise writable ulong storage for direct BigMul and managed forwarding calls.
Array elements must preserve all 64 bits across direct and forwarded output writes.

python -B tests/compat/bcl_audit/bigmul_slots.py --hosts HOSTS --runtime FX --out NEW
"""
import argparse
from pathlib import Path
import subprocess

from bigmul_out import GROUPS, TARGET, witness
from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from math_cases import choose
from migration import require
from scalar_cases import framework

SOURCE = """using System;
public static class Entry {
    public static ulong ParameterLow(ulong a, ulong b) {
        Math.BigMul(a, b, out a); return a;
    }
    public static ulong ParameterHigh(ulong a, ulong b) {
        return Math.BigMul(a, b, out b);
    }
    public static ulong Forward(ulong a, ulong b, ref ulong value) => Math.BigMul(a, b, out value);
    public static ulong Relay(ulong a, ulong b, ref ulong value) => Forward(a, b, ref value);
    public static ulong Output(ulong a, ulong b, out ulong value) => Math.BigMul(a, b, out value);
"""
ORACLE = r"""
    static void Site(string method) {
        var caller = typeof(Entry).GetMethod(method);
        var il = caller.GetMethodBody().GetILAsByteArray();
        int count = 0;
        for (int i = 0; i + 4 < il.Length; ++i) {
            if (il[i] != 0x28 || (il[i+4] != 0x0A && il[i+4] != 0x06)) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            var target = caller.Module.ResolveMethod(raw);
            var p = target.GetParameters();
            if (!target.IsStatic || target.IsGenericMethod || target.GetMethodBody() == null)
                throw new Exception(method);
            if (target.DeclaringType == typeof(Math) &&
                (target.Name != "BigMul" || p.Length != 3 || !p[2].IsOut || p[2].IsIn ||
                 Convert.ToHexString(caller.Module.ResolveSignature(raw)) != "00030B0B0B100B"))
                throw new Exception(method);
            Console.Error.WriteLine($"{method}\t{caller.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                                    $"{target.MetadataToken:X8}\t{target.DeclaringType.Name}.{target.Name}\t" +
                                    Convert.ToHexString(il));
            count++;
        }
        if (count != 1) throw new Exception(method);
    }
    static void Row(string name, Converter<int,int> test) {
        int[] x = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(x, test)));
        Site(name);
    }
    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
"""

VARIANTS = {
    "Parameter": "ulong value = Parameter{part}(a, b);",
    "ByRef": "ulong low = a; ulong high = Forward(a, b, ref low);",
    "Nested": "ulong low = b; ulong high = Relay(a, b, ref low);",
    "ByOut": "ulong high = Output(a, b, out ulong low);",
    "Element": "ulong[] data = new ulong[2]; ulong high = Math.BigMul(a, b, out data[1]); ulong low = data[1];",
    "RefElement": "ulong[] data = new ulong[2]; ulong high = Forward(a, b, ref data[1]); ulong low = data[1];",
}


def prepare(out):
    code = [SOURCE]
    methods = {}
    pairs = GROUPS["Alias"]
    a, b = (choose([f"0x{x:X}UL" for x in col]) for col in zip(*pairs, strict=True))
    for mode, body in VARIANTS.items():
        for i in range(4):
            part = "Low" if i < 2 else "High"
            value = "value" if mode == "Parameter" else part.lower()
            name = mode + "Word" + str(i)
            code.append(f"    public static int {name}(int x) {{ ulong a = {a}, b = {b}; "
                        f"{body.format(part=part)} return unchecked((int)({value} >> {32*(i%2)})); }}")
            methods[name] = [((u * v >> (i * 32)) + (1 << 31)) % (1 << 32) - (1 << 31) for u, v in pairs]
    code.append(ORACLE)
    helpers = ["ParameterLow", "ParameterHigh", "Forward", "Relay", "Output"]
    code.extend(f"        Site(nameof({name}));" for name in helpers)
    code.extend(f"        Row(nameof({name}), {name});" for name in methods)
    caller = build(out / "caller", "BigMulSlots", "\n".join([*code, "    }", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "oracle.log").write_bytes(proc.stderr)
    require(proc.returncode == 0, "oracle failure")
    core, *metadata = proc.stderr.decode("utf-8").splitlines()
    require(digest(Path(core)) == CORE, "reference CoreLib mismatch")
    sites = {name: site for name, *site in (line.split("\t") for line in metadata)}
    require(len(sites) == len(metadata) and list(sites) == [*helpers, *methods], "wrong call site inventory")
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    values = [line.split("\t") for line in proc.stdout.decode("ascii").splitlines()]
    require(len(values) == len(methods) and [r[1] for r in values if r[0] == "Entry"] == list(methods),
            "wrong .NET inventory")
    rows = {r[1]: list(map(int, r[2:])) for r in values}
    require(rows == methods, "reference differs from exact 128-bit products")
    return caller, rows, sites


def verify(hosts, runtime, out):
    fx = framework(runtime)
    out.mkdir(parents=True)
    caller, rows, sites = prepare(out)
    # Negative metadata fixture only. Both local parameter helpers share the
    # signature. Changing the first argument's signedness must invalidate
    # ldarga.s 0 but leave the second, still unsigned destination writable.
    data = caller.read_bytes()
    shape = bytes.fromhex("0500020B0B0B")
    require(data.count(shape) == 1, "ambiguous helper signature")
    mismatch = out / "signed" / caller.name
    mismatch.parent.mkdir()
    mismatch.write_bytes(data.replace(shape, bytes.fromhex("0500020B0A0B")))
    files = [mismatch, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", *fx, caller,
             out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    hashes = {file: digest(file) for file in files}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    summary = ["case\tmatched\tmissing_dependency\tinvalid_signed\tmatched_array\tmanaged_events"]
    for label, images, missing in [("full", fx, None), ("no-core", fx[:1], "assembly: missing identity"),
                                   ("no-facade", fx[1:], "unbound external method"),
                                   ("reverse", fx[::-1], None), ("signed-slot", fx, None)]:
        client = mismatch if label == "signed-slot" else caller
        observed, dispatch, managed = invoke(hosts, out, label, images, client, rows)
        calls, events, diagnostics = [], [], []
        matched = missing_count = array_matches = invalid = 0
        for name, values in rows.items():
            mode, index = name.split("Word")
            path = {"Parameter": ["ParameterLow" if int(index) < 2 else "ParameterHigh"],
                    "ByRef": ["Forward"], "Nested": ["Relay", "Forward"], "ByOut": ["Output"],
                    "Element": [], "RefElement": ["Forward"]}[mode]
            entry = "Entry::" + name
            current = name
            local = []
            for helper in path:
                method, il, operand, target, owner, _ = sites[current]
                require(operand == target == sites[helper][0] and owner == "Entry." + helper,
                        f"{name} incorrect local method")
                local.append(["Entry::" + current, il, "28", operand, entry, method])
                current = helper
            method, il, raw, target, owner, _ = sites[current]
            require(target == TARGET and raw.startswith("0A") and owner == "Math.BigMul",
                    f"{name} incorrect BigMul target")
            array = mode in ("Element", "RefElement")
            signed = client == mismatch and current == "ParameterLow"
            route = "reject" if missing or signed else "managed"
            actual = [observed[name, x] for x in INPUTS]
            wanted = answers(name, values, route)
            if signed:
                wanted = [(sentinel, 3) for sentinel, _ in wanted]
            require(actual == wanted, f"{label} {name} {actual}, see {out}")
            if route == "reject":
                if signed:
                    reason = "managed reference storage mismatch"
                    invalid += len(INPUTS)
                else:
                    reason = missing
                    missing_count += len(INPUTS)
                error = f"  invoke: 0x{method} {il}: {reason} [BigMulSlots.dll!Entry.{current}]"
                diagnostics.extend([error] * len(INPUTS))
                continue
            matched += len(INPUTS)
            if array:
                array_matches += len(INPUTS)
            pairs, chain = witness(name, sites[current][:5], route, hashes[client])
            pairs[0][0] = "Entry::" + current
            calls.extend((local + pairs) * len(INPUTS))
            events.extend(chain * len(INPUTS))
        log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
        require([line for line in log.splitlines() if "invoke:" in line] == diagnostics,
                label + " wrong first failure location")
        require(dispatch == calls, label + " unexpected call site or native substitution")
        require([line.split("\t") for line in managed.read_text().splitlines()] == events,
                label + " wrong BigMul, capability probe, software branch or return")
        require(matched + missing_count + invalid == 120 and array_matches == (0 if missing else 40), "wrong coverage")
        summary.append(f"{label}\t{matched}\t{missing_count}\t{invalid}\t{array_matches}\t{len(events)}")
        print(f"{label}: {matched} matched, {missing_count} missing dependency, "
              f"{invalid} invalid signed destinations, {array_matches} matched array rows, {len(events)} managed events")
    require(all(digest(p) == value for p, value in hashes.items()), "inputs changed")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, required=True, type=Path)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
