"""TASK-034 Decimal sign and extrema migration, Windows x64 .NET 10.0.14.

python -B tests/compat/bcl_audit/decimal_sign_extrema.py --hosts HOSTS --runtime FX --out NEW
Use --before OLD for the frozen native routes. Any path or output mismatch fails.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, answers, digest, invoke
from decimal_compare import metadata
from external_cases import build
from math_cases import choose
from migration import ROOT, require
from scalar_cases import reference
import scale_proof as proof


# Owner, name, MethodDef in the locked CoreLib, retired native operation.
OPS = {
    "Negate": ("decimal", "Negate", "060003BD", "00000013"),
    "Minus": ("decimal", "op_UnaryNegation", "060003E7", "00000013"),
    "Negative": ("decimal", "IsNegative", "0600042C", "0000002C"),
    "Positive": ("decimal", "IsPositive", "06000430", "0000002D"),
    "DecimalSign": ("decimal", "Sign", "0600041C", "00000011"),
    "MathSign": ("Math", "Sign", "06000689", "00000011"),
    "DecimalMax": ("decimal", "Max", "06000418", "00000015"),
    "DecimalMin": ("decimal", "Min", "0600041A", "00000016"),
    "MathMax": ("Math", "Max", "06000664", "00000015"),
    "MathMin": ("Math", "Min", "06000672", "00000016"),
}
LEFT = ["new decimal(0,0,0,true,28)", "new decimal(0,0,0,false,9)", "new decimal(-1,-1,-1,true,0)",
        "new decimal(1234567,-1,42,false,27)", "1.0000m"]
RIGHT = ["0m", "new decimal(0,0,0,true,0)", "-1.0m", "-0.5m", "1.0m"]

ORACLE = r"""
    static void Site(Type source, string method, Type owner, string name, Type result, int count)
    {
        var m = source.GetMethod(method);
        var il = m.GetMethodBody().GetILAsByteArray();
        int seen = 0;
        for (int i=0; i+4<il.Length; ++i)
        {
            if (il[i] != 0x28 || il[i+4] != 0x0A) continue;
            int token = BitConverter.ToInt32(il, i+1);
            var target = m.Module.ResolveMethod(token) as System.Reflection.MethodInfo;
            if (target == null || target.DeclaringType != owner || target.Name != name) continue;
            if (!target.IsStatic || target.ReturnType != result || target.GetParameters().Length != count ||
                Array.Exists(target.GetParameters(), p => p.ParameterType != typeof(decimal)))
                throw new Exception(method);
            Console.Error.WriteLine($"{method}\t{m.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                                    $"{target.MetadataToken:X8}\t{owner.FullName}::{name}");
            ++seen;
        }
        if (seen != 1) throw new Exception(method);
    }

    static void Row(string name, Converter<int,int> test, Type owner, string op, Type result, int count)
    {
        int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(xs, test)));
        Site(typeof(Entry), name, owner, op, result, count);
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(decimal).Assembly.Location);
"""


def prepare(out):
    wrappers = ["using System;", "public static class Bridge {"]
    entry = ["using System;", "public static class Entry {"]
    checks, cases = [], {}
    for key, (owner, op, _, _) in OPS.items():
        binary = op in ("Min", "Max")
        result = "bool" if op.startswith("Is") else "int" if op == "Sign" else "decimal"
        count = 2 if binary else 1
        parameters = "decimal a, decimal b" if binary else "decimal a"
        args = "a, b" if binary else "a"
        direct = "-a" if key == "Minus" else f"{owner}.{op}({args})"
        wrappers.append(f"public static {result} {key}({parameters}) => {direct};")
        checks.append(f'Site(typeof(Bridge), "{key}", typeof({owner}), "{op}", typeof({result}), {count});')
        for foreign in (False, True):
            target, method = ("Bridge", key) if foreign else (owner, op)
            expr = f"Bridge.{key}({args})" if foreign else direct
            for word in range(4 if result == "decimal" else 1):
                name = ("Foreign" if foreign else "Direct") + key + str(word)
                cases[name] = key
                setup = f"decimal a={choose(LEFT)};" + (f"decimal b={choose(RIGHT)};" if binary else "")
                observe = f"decimal.GetBits({expr})[{word}]" if result == "decimal" else expr
                if result == "bool":
                    observe += " ? 1 : 0"
                entry.append(f"public static int {name}(int x) {{ {setup} return {observe}; }}")
                checks.append(f'Row("{name}", {name}, typeof({target}), "{method}", typeof({result}), {count});')
    bridge = build(out / "bridge", "SignBridge", "\n".join([*wrappers, "}"]), PROJECT)
    caller = build(out / "caller", "SignExtrema", "\n".join([*entry, ORACLE, *checks, "    }", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT + reference("SignBridge", "bridge"))
    require(digest(bridge) == digest(caller.with_name(bridge.name)), "oracle bridge")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, timeout=90, check=True)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    return caller, bridge, cases


def frame_at(event, route):
    require(isinstance(event, proof.LinkedFrame) and event.outcome == "return" and event.row == route,
            f"wrong managed edge {route}")
    return event.children


def inspect(events, selected, cases, sites, caller, bridge, meta):
    roots = iter(proof.parse_events(events))
    hits = Counter()
    for name in selected:
        entry = "Entry::" + name
        key = cases[name]
        owner, op, token, _ = OPS[key]
        for i in range(len(INPUTS)):
            root, site, source = next(roots), sites[name], caller
            if name.startswith("Foreign"):
                root, = frame_at(root, (entry, source, *site[:3], bridge, *site[3:]))
                site, source = sites[key], bridge
            children = frame_at(root, (entry, source, *site[:3], CORE, *site[3:]))
            current = token
            if owner == "Math":
                current = OPS["Decimal" + op][2]
                offset = "IL_0001" if op == "Sign" else "IL_0002"
                child, = children
                children = frame_at(child, (entry, CORE, token, offset, current,
                                            CORE, current, "System.Decimal::" + op))
            if op in ("Min", "Max"):
                common, = children
                frame_at(common, (entry, CORE, current, "IL_0004", "06000473",
                                  CORE, "06000473", "System.Decimal+DecCalc::VarDecCmp"))
                node = proof.comparison(0x12, proof.number(LEFT[i]), proof.number(RIGHT[i]), Counter()).children[0]
                proof.inspect_node(meta, common, node, entry, f"{name}/{i}", hits, root=True)
            else:
                leaves = []
                if op == "Sign":
                    leaves = [("IL_0002", "0600044E", "get_Low64"), ("IL_0009", "0600044B", "get_High")]
                if op in ("Negate", "op_UnaryNegation"):
                    leaves = [("IL_000E", "06000398", ".ctor")]
                for child, (offset, target, method) in zip(children, leaves, strict=True):
                    require(not frame_at(child, (entry, CORE, current, offset, target, CORE, target,
                                                 "System.Decimal::" + method)), "extra managed dependency")
    require(next(roots, None) is None, "unexpected root call")


def verify(args):
    fx, out = args.runtime.resolve(), args.out.resolve()
    require(not out.is_relative_to(fx) and all(digest(fx / f) == h for f, h in IMAGES.items()), "runtime")
    out.mkdir(parents=True)
    proof.imports(ROOT)
    facade, core = [fx / name for name in IMAGES]
    caller, bridge, cases = prepare(out)
    meta = metadata(out, caller, core)
    image, *lines = (out / "sites.tsv").read_text(encoding="utf-8").splitlines()
    sites = {key: row for key, *row in (line.split("\t") for line in lines)}
    records = proof.rows(out / "oracle.tsv")
    require(digest(Path(image)) == CORE and len(lines) == len(sites) == len(cases) + len(OPS)
            and len(records) == len(cases) == 56 and
            [row[1] for row in records if row[0] == "Entry" and len(row) == 7] == list(cases), "oracle")
    for name, key in cases.items():
        owner, op, token, _ = OPS[key]
        target = ["System.Decimal", "System.Math"][owner == "Math"] + "::" + op
        require(sites[key][3:] == [token, target], "wrong CoreLib method " + key)
        wanted = [sites[key][0], "Bridge::" + key] if name.startswith("Foreign") else [token, target]
        require(sites[name][3:] == wanted, "wrong caller target " + name)
    rows = {name: list(map(int, values)) for _, name, *values in records}
    direct = {n: row for n, row in rows.items() if n.startswith("Direct")}
    foreign = {n: row for n, row in rows.items() if n.startswith("Foreign")}
    sample = {n: row for n, row in direct.items() if n.endswith("0")}
    require(len(sample) == len(OPS) and len(direct) == len(foreign) == 28, "group size")
    hosts = args.hosts.resolve()
    jobs = [("direct", hosts, [facade, core], direct, "managed"),
            ("foreign", hosts, [bridge, facade, core], foreign, "managed"),
            ("missing", hosts, [], sample, "reject"),
            ("no-core", hosts, [facade], sample, "reject"),
            ("no-facade", hosts, [core], sample, "reject"),
            ("restored", hosts, [core, facade], sample, "managed")]
    files = [Path(__file__), caller, bridge, facade, core, out / "sites.tsv", out / "oracle.tsv"]
    if args.before:
        before = args.before.resolve()
        jobs[:0] = [("old-direct", before, [facade, core], direct, "legacy"),
                    ("old-foreign", before, [bridge, facade, core], foreign, "reject")]
    for _, folder, _, _, _ in jobs:
        files.extend(folder / f for f in ("priority_plain.exe", "bcl_audit_host.exe"))
    hashes = {p: digest(p) for p in set(files)}
    (out / "inputs.sha256").write_text("".join(f"{hashes[p]}  {p}\n" for p in sorted(hashes)), encoding="utf-8")
    retired = {op[3] for op in OPS.values()}
    for label, folder, images, selected, route in jobs:
        actual, trace, managed = invoke(folder, out, label, images, caller, selected)
        events = proof.rows(managed)
        for name, expected in selected.items():
            require([actual[name, x] for x in INPUTS] == answers(name, expected, route), label + "/" + name)
            if route == "reject":
                continue
            entry = "Entry::" + name
            token, offset, raw, target, owner = sites[name]
            dispatch = [row for row in trace if row[1] == offset and row[4:] == [entry, token]]
            call = [entry, offset, "28", raw, entry, token]
            old = [entry, offset, "100C7", OPS[cases[name]][3], entry, token]
            linked = [owner, offset, "20000", target, entry, token]
            require(dispatch == [call, old if route == "legacy" else linked] * len(INPUTS), "dispatch " + name)
        if route == "managed":
            require(not any(r[2] == "100C7" and r[3] in retired for r in trace), "retired operator dispatched")
            inspect(events, selected, cases, sites, hashes[caller], hashes[bridge], meta)
        else:
            require(not events and (route == "legacy" or not trace), "unexpected execution")
        print("PASS", label, route, len(selected) * len(INPUTS), "rows per host", len(events), "events", flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--before", type=Path, help="original host directory with the native operators")
    verify(parser.parse_args())
