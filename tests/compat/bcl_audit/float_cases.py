"""TASK-054 mixed Single/Double IsNaN and unsigned BitConverter migration."""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, digest, invoke
from external_cases import build
from float_bits import check_patterns
from math_cases import cast, choose
from migration import require
from scalar_cases import framework, reference


# Each tuple contains C# input and result, full target, MethodDef, caller signature,
# native operation, and the BitCast MethodSpec in the locked 10.0.14 CoreLib.
TARGETS = {
    "SingleNaN": ("float", "bool", "Single.IsNaN", "06001D95", "0001020C", "390C", None),
    "DoubleNaN": ("double", "bool", "Double.IsNaN", "0600120D", "0001020D", "390D", None),
    "SingleBits": ("float", "uint", "BitConverter.SingleToUInt32Bits", "06000D51", "0001090C", "39", "2B00023B"),
    "DoubleBits": ("double", "ulong", "BitConverter.DoubleToUInt64Bits", "06000D4F", "00010B0D", "3B", "2B000239"),
    "BitsSingle": ("uint", "float", "BitConverter.UInt32BitsToSingle", "06000D52", "00010C09", "3C", "2B00023C"),
    "BitsDouble": ("ulong", "double", "BitConverter.UInt64BitsToDouble", "06000D50", "00010D0B", "3D", "2B00023A"),
}
# Keep the signed input aliases. Read floating results via byte arrays so neither
# SingleToInt32Bits nor DoubleToInt64Bits has to serve as its own control.
NATIVE = {
    "Int32BitsToSingle": ("Int32BitsToSingle", "06000D4C", "00010C08", "3C"),
    "Int64BitsToDouble": ("Int64BitsToDouble", "06000D4A", "00010D0A", "3D"),
    "GetBytesSingle": ("GetBytes", "06000D28", "00011D050C", "08"),
    "GetBytesDouble": ("GetBytes", "06000D2A", "00011D050D", "09"),
    "ToInt32": ("ToInt32", "06000D30", "0002081D0508", "1E"),
    "ToInt64": ("ToInt64", "06000D32", "00020A1D0508", "20"),
}
PATTERNS = {
    32: (0, 0x80000000, 0x7F800000, 0xFF800000, 1,
         0x7FC12345, 0xFFC56789, 0x7F800001, 0xFF812345, 0x80000001,
         0x007FFFFF, 0x00800000, 0xFF7FFFFF, 0xBF800001, 0x7FBFFFFF),
    64: (0, 0x8000000000000000, 0x7FF0000000000000, 0xFFF0000000000000, 1,
         0x7FF80000DEADBEEF, 0xFFFC012389ABCDEF, 0x7FF0000000000001, 0xFFF4000076543210, 0x8000000000000001,
         0x000FFFFFFFFFFFFF, 0x0010000000000000, 0xFFEFFFFFFFFFFFFF, 0xBFF0000000000001, 0x7FF0000100000000),
}


def entries():
    for kind, bits in (("Single", 32), ("Double", 64)):
        from_int, to_int = f"Int{bits}BitsTo{kind}", f"ToInt{bits}"
        check_patterns(bits, PATTERNS[bits], 15)
        for first in range(0, 15, 5):
            samples = PATTERNS[bits][first:first+5]
            integer = "int" if bits == 32 else "long"
            raw = choose([cast(integer, f"0x{p:X}UL") for p in samples])
            number = f"BitConverter.{from_int}({raw})"
            for key in (kind + "NaN", kind + "Bits", "Bits" + kind, "Signed" + kind):
                signed, nan, backwards = key.startswith("Signed"), key.endswith("NaN"), key.startswith("Bits")
                for prefix in (("",) if signed else ("", "Foreign")):
                    if signed:
                        value, order = number, [from_int]
                    else:
                        op = "FloatBridge." + key if prefix else TARGETS[key][2]
                        value = f"{op}({cast('u'+integer, raw) if backwards else number})"
                        order = [key] if backwards else [from_int, key]
                    if nan:
                        value = "(" + value + " ? 1 : 0)"
                    elif signed or backwards:
                        value = f"BitConverter.{to_int}(BitConverter.GetBytes({value}), 0)"
                        order.extend(("GetBytes" + kind, to_int))
                    for word in range(1 if nan else bits // 32):
                        name = f"{prefix}{key}_{first//5}_{word}"
                        result = value if word == 0 else f"((ulong){value} >> 32)"
                        # Independent sanity check of the .NET oracle and every returned Int32 word.
                        infinity = 0x7F800000 if bits == 32 else 0x7FF0000000000000
                        expected = [int((p & ((1 << (bits-1))-1)) > infinity) if nan else
                                    ((p >> (32*word)) + (1 << 31)) % (1 << 32) - (1 << 31) for p in samples]
                        yield name, order, cast("int", result), expected


ORACLE = r"""
    static void Sites(Type owner, string name)
    {
        var caller = owner.GetMethod(name);
        var il = caller.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            var target = caller.Module.ResolveMethod(raw);
            if (!target.IsStatic) throw new Exception(name);
            Console.Error.WriteLine($"{name}\t{caller.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                $"{target.MetadataToken:X8}\t{target.DeclaringType.FullName}::{target.Name}\t" +
                Convert.ToHexString(caller.Module.ResolveSignature(raw)));
        }
    }
    static void Row(string name, Converter<int,int> f)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs,f)));
        Sites(typeof(Entry), name);
    }
    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
"""


def prepare(out):
    library = ["using System;", "public static class FloatBridge", "{"]
    code = ["using System;", "public static class Entry", "{"]
    checks = []
    for key, (arg, result, api, *_) in TARGETS.items():
        library.append(f"    public static {result} {key}({arg} x) => {api}(x);")
        checks.append(f'        Sites(typeof(FloatBridge), "{key}");')
    bridge = build(out / "bridge", "FloatBridge", "\n".join([*library, "}"]), PROJECT)
    order, expected = {}, {}
    for name, calls, expression, values in entries():
        code.append(f"    public static int {name}(int x) => {expression};")
        checks.append(f"        Row(nameof({name}), {name});")
        order[name], expected[name] = calls, values
    caller = build(out / "caller", "FloatClient", "\n".join([*code, ORACLE, *checks, "    }", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT + reference("FloatBridge", "bridge"))
    require(digest(caller.with_name(bridge.name)) == digest(bridge), "wrapper copy drift")
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, timeout=90, check=True)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    core_path, *metadata = proc.stderr.decode("utf8").splitlines()
    require(digest(Path(core_path)) == CORE, "oracle CoreLib drift")
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    sites = defaultdict(list)
    for line in metadata:
        name, *fields = line.split("\t")
        sites[name].append(fields)
    lines = [s.split("\t") for s in proc.stdout.decode("ascii").splitlines()]
    require([r[:2] for r in lines] == [["Entry", k] for k in order] and len(order) == 57, "oracle inventory")
    rows = {r[1]: list(map(int, r[2:])) for r in lines}
    for name in order:
        require(rows[name] == expected[name], f"oracle bits {name} {rows[name]} != {expected[name]}")
    return caller, bridge, order, rows, sites


def check_sites(order, sites):
    require(set(sites) == set(TARGETS) | set(order), "incorrect site inventory")
    for name, calls in {**order, **{k: [k] for k in TARGETS}}.items():
        require(len(calls) == len(sites[name]), "wrong site count " + name)
        for key, site in zip(calls, sites[name]):
            if key in NATIVE:
                api, token, sig, _ = NATIVE[key]
                owner = "System.BitConverter::" + api
            else:
                _, _, op, token, sig, _, _ = TARGETS[key]
                owner = "System." + op.replace(".", "::")
                if name.startswith("Foreign"):
                    token, owner = sites[key][0][0], "FloatBridge::" + key
            require(site[3:] == [token, owner, sig], "wrong MemberRef " + name)


def witness(name, calls, sites, client, library, route):
    entry = "Entry::" + name
    dispatch, events = [], []
    if route == "reject":
        return dispatch, events
    for key, row in zip(calls, sites[name]):
        method, site, raw, token, owner, _ = row
        dispatch.append([entry, site, "28", raw, entry, method])
        if key in NATIVE or route == "legacy":
            code = NATIVE[key][3] if key in NATIVE else TARGETS[key][5]
            native = "100E5" if key.endswith("NaN") else "100A3"
            dispatch.append([entry, site, native, code.zfill(8), entry, method])
            continue
        dispatch.append([owner, site, "20000", token, entry, method])
        foreign = name.startswith("Foreign")
        frames = [[entry, client, method, site, raw, library if foreign else CORE, token, owner]]
        if foreign:
            inner = sites[key][0]
            frames.append([entry, library, *inner[:3], CORE, *inner[3:5]])
        events.extend(frame + ["enter"] for frame in frames)
        spec = TARGETS[key][-1]
        if spec:
            events.append([entry, CORE, TARGETS[key][3], "IL_0001", spec, CORE, "06008369",
                           "System.Runtime.CompilerServices.Unsafe::BitCast", "service"])
        events.extend(frame + ["return"] for frame in reversed(frames))
    return dispatch * 5, events * 5


def verify(hosts, runtime, out, phase):
    fx = framework(runtime)
    out.mkdir(parents=True)
    caller, bridge, order, rows, sites = prepare(out)
    check_sites(order, sites)
    client, library = digest(caller), digest(bridge)
    inputs = [hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", *fx, caller, bridge,
              out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    hashes = {p: digest(p) for p in inputs}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    direct = {k: v for k, v in rows.items() if not k.startswith(("Signed", "Foreign"))}
    foreign = {k: v for k, v in rows.items() if k.startswith("Foreign")}
    signed = {k: v for k, v in rows.items() if k.startswith("Signed")}
    jobs = [
        ("direct", direct, fx, "legacy" if phase == "baseline" else "managed"),
        ("foreign", foreign, [bridge, *fx], "reject" if phase == "baseline" else "managed"),
        ("absent", direct, [], "reject" if phase == "removed" else "legacy"),
        ("no-bridge", foreign, fx, "reject"), ("bridge-only", foreign, [bridge], "reject"),
        ("signed", signed, fx, "legacy"), ("signed-absent", signed, [], "legacy"),
    ]
    if phase == "removed":
        jobs.extend([("no-core", direct, fx[:1], "reject"), ("no-facade", direct, fx[1:], "reject")])
    summary = ["phase\tcase\troute\trows\tmanaged_events\tbitcast_services"]
    for label, selected, images, route in jobs:
        observed, dispatch, managed = invoke(hosts, out, label, images, caller, selected)
        events = [s.split("\t") for s in managed.read_text().splitlines()]
        want_dispatch, want_events = [], []
        for name, values in selected.items():
            for x, value in zip(INPUTS, values):
                sentinel = 2147483647 if value == -2147483648 else -2147483648
                want = (sentinel, 5) if route == "reject" else (value, 0)
                require(observed[name, x] == want, f"{label} {name} {x} expected {want}, got {observed[name,x]}")
            pairs, frames = witness(name, order[name], sites, client, library, route)
            want_dispatch.extend(pairs)
            want_events.extend(frames)
        require(dispatch == want_dispatch, "wrong caller, target or signed alias in " + label)
        require(events == want_events, "wrong frame, image, BitCast or return in " + label)
        count, services = len(selected) * 5, sum(e[-1] == "service" for e in events)
        summary.append(f"{phase}\t{label}\t{route}\t{count}\t{len(events)}\t{services}")
        print(f"PASS {phase} {label} {route} rows={count} events={len(events)} bitcasts={services}", flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "inputs changed during execution")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--phase", choices=("baseline", "prefer", "removed"), required=True)
    opts = parser.parse_args()
    verify(opts.hosts.resolve(), opts.runtime.resolve(), opts.out.resolve(), opts.phase)

