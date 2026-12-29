"""TASK-054 floating Min/Max, Windows x64, 10.0.14, original entry and nested BitCast.

Run from the repository root using a fresh output directory.
python -B tests/compat/bcl_audit/minmax_cases.py --hosts HOSTS --runtime FX --out NEW --phase removed
Use baseline before migration, prefer while both choices exist, removed after deleting the bindings.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from float_bits import check_patterns, minmax_bits
from math_cases import choose
from migration import require
from scalar_cases import framework, reference

# System.Private.CoreLib.dll, SHA-256 checked by framework(). Tokens are test evidence only.
# The two tags distinguish otherwise identical names on Math.
TARGETS = {
    "D_Double_Max": "0600128A", "D_Double_Min": "0600128D",
    "D_Math_Max": "06000665", "D_Math_Min": "06000673",
    "S_Math_Max": "0600066B", "S_Math_Min": "06000679",
    "S_MathF_Max": "060006BD", "S_MathF_Min": "060006BF",
    "S_Single_Max": "06001E12", "S_Single_Min": "06001E15",
}
# Keep result inspection independent of the signed conversions under test.
# Each wrapper calls its input conversion twice, then GetBytes and a single array reader.
OBSERVERS = {
    "D": (("Int64BitsToDouble", "06000D4A", "00010D0A", "0000003D"),
          ("GetBytes", "06000D2A", "00011D050D", "00000009"),
          ("ToInt64", "06000D32", "00020A1D0508", "00000020")),
    "S": (("Int32BitsToSingle", "06000D4C", "00010C08", "0000003C"),
          ("GetBytes", "06000D28", "00011D050C", "00000008"),
          ("ToInt32", "06000D30", "0002081D0508", "0000001E")),
}
INTEGER = {
    "I_Math_Min": ("Math.Min(x, 2)", "06000675"), "I_Math_Max": ("Math.Max(x, -2)", "06000667"),
    "I_Int_Min": ("int.Min(x, 2)", "060016A9"), "I_Int_Max": ("int.Max(x, -2)", "060016A7"),
    "I_Long_Min": ("(int)Math.Min((long)x, 2L)", "0000020A"),
    "I_Long_Max": ("(int)Math.Max((long)x, -2L)", "0000030A"),
    "I_Byte_Min": ("Math.Min((byte)x, (byte)22)", "00000205"),
    "I_Byte_Max": ("Math.Max((byte)x, (byte)22)", "00000305"),
}

# z = zero, p = 1.5, i = infinity, d = smallest subnormal, q/s = quiet/signaling NaNs.
# Upper case sets the sign bit and uses another payload for NaNs.
PAIRS = ("zZ", "Zz", "ZZ", "zz", "pp", "PP", "pP", "Pp", "iI", "Ii",
         "II", "dD", "qp", "PQ", "qQ", "Qq", "sp", "PS", "sS", "Ss")


def patterns(tag):
    if tag == "S":
        p, inf, q, nq, s, ns = 0x3FC00000, 0x7F800000, 0x7FC12345, 0xFFC54321, 0x7F800123, 0xFF800ABC
    else:
        p, inf = 0x3FF8000000000000, 0x7FF0000000000000
        q, nq, s, ns = 0x7FF81234ABCDEF01, 0xFFF8CDEF45670123, 0x7FF00123456789AB, 0xFFF0023456789ABC
    sign = 1 << (31 if tag == "S" else 63)
    return dict(z=0, Z=sign, p=p, P=p | sign, i=inf, I=inf | sign, d=1, D=1 | sign, q=q, Q=nq, s=s, S=ns)


def wrappers(tag, target, batch, repeat):
    bits = patterns(tag)
    load, pack, read = (item[0] for item in OBSERVERS[tag])
    cast = "int" if tag == "S" else "long"
    operands = []
    for slot in (0, 1):
        value = choose([f"unchecked(({cast})0x{bits[pair[slot]]:X}UL)" for pair in batch])
        operands.append(f"BitConverter.{load}({value})")
    call = f"{target}(a, b)"
    if repeat:
        call = f"{target}({call}, b)"
    raw = f"BitConverter.{read}(BitConverter.{pack}({call}), 0)"
    for word in ("Lo", "Hi") if tag == "D" else ("Lo",):
        result = raw if word == "Lo" else f"((ulong){raw} >> 32)"
        yield word, f"var a = {operands[0]}; var b = {operands[1]}; return unchecked((int){result});"


# Inspect the generated static wrappers only, never arbitrary assemblies. Require the exact
# sequence of MemberRefs later, including both sites of the repeated call.
ORACLE = r"""
    private static void Inspect(Type owner)
    {
        foreach (var m in owner.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly))
        {
            if (m.Name == "Main") continue;
            var il = m.GetMethodBody().GetILAsByteArray();
            for (int i = 0; i + 4 < il.Length; i++)
            {
                if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
                int raw = BitConverter.ToInt32(il, i+1);
                var t = (MethodInfo)m.Module.ResolveMethod(raw);
                if (!t.IsStatic || t.IsGenericMethod) throw new Exception(m.Name);
                Console.Error.WriteLine($"{owner.Name}::{m.Name}\t{m.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                    $"{t.MetadataToken:X8}\t{t.DeclaringType.FullName}::{t.Name}\t" +
                    Convert.ToHexString(m.Module.ResolveSignature(raw)));
                i += 4;
            }
        }
    }
    private static void Write(string name, Converter<int,int> f)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, f)));
    }
    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        Inspect(typeof(Entry)); Inspect(typeof(Bridge)); Inspect(typeof(Leaf));
"""


def prepare(out):
    libraries = {"Leaf": [], "Bridge": []}
    methods, specs = {}, {}
    for key in TARGETS:
        tag, owner, op = key.split("_")
        kind = "float" if tag == "S" else "double"
        decl = f"public static {kind} {key}({kind} a, {kind} b)"
        libraries["Leaf"].append(f"{decl} => {owner}.{op}(a, b);")
        libraries["Bridge"].append(f"{decl} => Leaf.{key}(a, b);")
        for route in ("direct", "chain", "repeat"):
            target = f"Bridge.{key}" if route == "chain" else f"{owner}.{op}"
            for start in ((0, 15) if route == "repeat" else range(0, 20, 5)):
                for word, body in wrappers(tag, target, PAIRS[start:start+5], route == "repeat"):
                    name = f"{route}_{key}_{start}_{word}"
                    methods[name] = body
                    specs[name] = (route, key, start, word)
    methods.update({name: f"return unchecked({expr});" for name, (expr, _) in INTEGER.items()})
    for name, body in libraries.items():
        code = f"using System;\npublic static class {name} {{\n" + "\n".join(body) + "\n}"
        build(out / name, name, code, PROJECT + (reference("Leaf", "Leaf") if name == "Bridge" else ""))
    entries = [f"    public static int {name}(int x) {{ {body} }}" for name, body in methods.items()]
    writers = [f"        Write(nameof({name}), {name});" for name in methods]
    source = "\n".join(["using System;", "using System.Reflection;", "public static class Entry {",
                        *entries, ORACLE, *writers, "    }", "}"])
    caller = build(out / "caller", "MinMax", source, "<OutputType>Exe</OutputType>" + PROJECT +
                   reference("Bridge", "Bridge"))
    dlls = [caller, caller.with_name("Bridge.dll"), caller.with_name("Leaf.dll")]
    run = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         capture_output=True, check=True, timeout=90)
    (out / "oracle.tsv").write_bytes(run.stdout)
    (out / "sites.tsv").write_bytes(run.stderr)
    core, *metadata = run.stderr.decode("utf-8").splitlines()
    require(digest(Path(core)) == CORE, "wrong oracle CoreLib")
    rows = [line.split("\t") for line in run.stdout.decode("ascii").splitlines()]
    require(len(rows) == len(methods) == 148 and
            [r[1] for r in rows if len(r) == 7 and r[0] == "Entry"] == list(methods), "oracle inventory")
    sites = defaultdict(list)
    for line in metadata:
        name, *fields = line.split("\t")
        sites[name].append(fields)
    require(len(sites) == len(methods) + 20, "wrapper inventory")
    return dlls, specs, sites, {r[1]: list(map(int, r[2:])) for r in rows}


def linked(entry, key, pair, outer, images, sites):
    """Build the complete enter/service/return sequence, scoped by calling image."""
    tag, owner, op = key.split("_")
    sig = "0002" + ("0C" if tag == "S" else "0D") * 3
    frames = []
    source, call = images[0], outer
    if entry.startswith("Entry::chain_"):
        for image, wrapper in zip(images[1:], ("Bridge", "Leaf")):
            name = wrapper + "::" + key
            inner, = sites[name]
            require(call[3:] == [inner[0], name, sig], "wrong foreign method " + name)
            frames.append([entry, source, *call[:3], image, *call[3:5]])
            source, call = image, inner
    require(call[3:] == [TARGETS[key], f"System.{owner}::{op}", sig], "wrong target " + key)
    frames.append([entry, source, *call[:3], CORE, *call[3:5]])

    # Single -> MathF -> Math. Double -> Math. Every forwarder calls at IL_0002.
    while owner != "Math":
        owner = "MathF" if owner == "Single" else "Math"
        token = TARGETS[f"{tag}_{owner}_{op}"]
        frames.append([entry, CORE, frames[-1][6], "IL_0002", token, CORE, token, f"System.{owner}::{op}"])
    # Repeat uses only equal values or NaNs, so the second comparison takes the same branch.
    return extrema_events(entry, tag, pair[0] == pair[1] or pair.lower() == "zz", frames)


def extrema_events(entry, tag, equal, frames):
    """Math.Min/Max and Single/Double.MinNumber/MaxNumber share these two IL branches."""
    def edge(pos, token, name):
        frames.append([entry, CORE, frames[-1][6], pos, token, CORE, token, "System." + name])

    middle = []
    typ = "Single" if tag == "S" else "Double"
    if equal:
        edge("IL_0017", "06001D97" if tag == "S" else "0600120F", typ + "::IsNegative")
        name, token = ("SingleToInt32Bits", "06000D4B") if tag == "S" else ("DoubleToInt64Bits", "06000D49")
        edge("IL_0001", token, "BitConverter::" + name)
        spec = "2B000237" if tag == "S" else "2B000235"  # Single -> Int32 or Double -> Int64
        middle.append([entry, CORE, token, "IL_0001", spec, CORE, "06008369",
                       "System.Runtime.CompilerServices.Unsafe::BitCast", "service"])
    else:
        edge("IL_0005", "06001D95" if tag == "S" else "0600120D", typ + "::IsNaN")
    return [f + ["enter"] for f in frames] + middle + [f + ["return"] for f in reversed(frames)]


def expected(selected, route, specs, sites, images):
    dispatch, managed = [], []
    if route == "reject":
        return dispatch, managed
    for name in selected:
        entry = "Entry::" + name
        calls = sites[entry]
        if name in INTEGER:
            operation = INTEGER[name][1]
            require(len(calls) == 1, "wrong integer caller")
        else:
            group, key, start, _ = specs[name]
            tag = key[0]
            require(len(calls) == (6 if group == "repeat" else 5), "wrong float caller")
            load, pack, read = OBSERVERS[tag]
            observers = {0: load, 1: load, len(calls)-2: pack, len(calls)-1: read}
        for i in range(5):
            for index, call in enumerate(calls):
                caller, site, raw, method, target, sig = call
                row = [entry, site, "28", raw, entry, caller]
                if name in INTEGER and operation.startswith("06"):
                    require(sig == "0002080808" and method == operation, "wrong Int32 overload")
                    if name.startswith("I_Int_"):
                        nested = INTEGER["I_Math_" + name[-3:]][1]
                        managed.append([entry, CORE, method, "IL_0002", nested, CORE, nested, "System.Math::" + name[-3:]])
                    managed.append([entry, images[0], caller, site, raw, CORE, method, target])
                    continue
                dispatch.append(row)
                if name in INTEGER:
                    require(sig == "0002" + operation[-2:] * 3 and target == "System.Math::" + name[-3:],
                            "wrong control overload")
                    hit = [entry, site, "100E5", operation]
                elif index in observers:
                    observer, token, signature, code = observers[index]
                    require((target, method, sig) == ("System.BitConverter::" + observer, token, signature),
                            "wrong observer")
                    hit = [entry, site, "100A3", code]
                elif route == "native":
                    require(method == TARGETS[key], "wrong native target")
                    code = ("000003" if key.endswith("Max") else "000002") + ("0C" if tag == "S" else "0D")
                    hit = [entry, site, "100E5", code]
                else:
                    managed.extend(linked(entry, key, PAIRS[start+i], call, images, sites))
                    hit = [target, site, "20000", method]
                dispatch.append(hit + [entry, caller])
    return dispatch, managed


def bits(out, specs, rows):
    # Both operand orders matter for signed zeros and for two distinct NaN payloads.
    require(len(PAIRS) == len(set(PAIRS)) == 20 and {"zZ", "Zz", "qQ", "Qq", "sS", "Ss"} <= set(PAIRS),
            "missing Min/Max input pairs")
    for tag, width in (("S", 32), ("D", 64)):
        values = patterns(tag)
        check_patterns(width, {values[k] for pair in PAIRS for k in pair}, 12)
    table = ["route\tmethod\tcase\tleft\tright\toracle"]
    for name, (group, key, start, word) in specs.items():
        if word != "Lo":
            continue
        raw = patterns(key[0])
        width = 16 if key[0] == "D" else 8
        for i, low in enumerate(rows[name]):
            value = low & 0xffffffff
            if width == 16:
                value |= (rows[name[:-2]+"Hi"][i] & 0xffffffff) << 32
            pair = PAIRS[start+i]
            a, b = map(raw.get, pair)
            expected = minmax_bits(width * 4, key.rsplit("_", 1)[1], a, b)
            require(value == expected, f"wrong Min/Max bits {name} {pair}: {value:X} != {expected:X}")
            table.append(f"{group}\t{key}\t{pair}\t{a:0{width}X}\t{b:0{width}X}\t{value:0{width}X}")
    require(len(table) == 501, "missing floating-point results")
    (out / "bits.tsv").write_text("\n".join(table) + "\n", encoding="ascii")


def verify(hosts, runtime, out, phase):
    fx = framework(runtime)
    out.mkdir(parents=True)
    dlls, specs, sites, rows = prepare(out)
    bits(out, specs, rows)
    caller, bridge, leaf = dlls
    inputs = [hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", *fx, *dlls,
              out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    hashes = {p: digest(p) for p in inputs}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    images = [hashes[dll] for dll in dlls]
    full = "native" if phase == "baseline" else "managed"
    fallback = "reject" if phase == "removed" else "native"
    jobs = [
        ("direct", "direct", fx, full),
        ("repeat", "repeat", fx, full),
        ("chain", "chain", [*fx, bridge, leaf], "reject" if phase == "baseline" else "managed"),
        ("control", "I", fx, "integer"),
        ("absent", "direct", [], fallback),
        ("no-core", "direct", fx[:1], "native" if phase == "baseline" else "reject"),
        ("no-facade", "direct", fx[1:], fallback),
        ("no-bridge", "chain", [*fx, leaf], "reject"),
        ("no-leaf", "chain", [*fx, bridge], "reject"),
        ("chain-only", "chain", [bridge, leaf], "reject"),
        ("chain-no-core", "chain", [fx[0], bridge, leaf], "reject"),
        ("chain-no-facade", "chain", [fx[1], bridge, leaf], "reject"),
    ]
    summary = ["phase\tcase\troute\trows\tmanaged_events\tservices"]
    for label, prefix, loaded, route in jobs:
        selected = {k: v for k, v in rows.items() if k.startswith(prefix + "_")}
        observed, trace, path = invoke(hosts, out, label, loaded, caller, selected)
        for name, values in selected.items():
            require([observed[name, x] for x in INPUTS] == answers(name, values, route), f"{label}/{name}: wrong bits or status")
        events = [r.split("\t") for r in path.read_text().splitlines()]
        dispatch, managed = expected(selected, route, specs, sites, images)
        require(trace == dispatch, label + " wrong dispatch or physical call site")
        require(events == managed, label + " wrong method, instance, branch, service or return")
        count = len(selected) * 5
        services = sum(r[-1] == "service" for r in events)
        summary.append(f"{phase}\t{label}\t{route}\t{count}\t{len(events)}\t{services}")
        print(f"PASS {phase} Min/Max {label} {route} rows={count} events={len(events)} services={services}")
    require(all(digest(p) == h for p, h in hashes.items()), "inputs changed during execution")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("hosts", "runtime", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--phase", choices=("baseline", "prefer", "removed"), required=True)
    opts = parser.parse_args()
    verify(opts.hosts.resolve(), opts.runtime.resolve(), opts.out.resolve(), opts.phase)
