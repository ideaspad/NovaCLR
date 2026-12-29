"""Trace static Decimal comparisons sharing CoreLib DecCalc.VarDecCmp on .NET 10.0.14 x64.

Use --hosts DIR --runtime FX --out NEW. Optional --before and --prefer take
the historical and intermediate host directories to run the same assemblies.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, answers, digest, invoke
from decimal_compare import metadata, operands
from decimal_scale import table
from external_cases import build
from math_cases import choose
from migration import ROOT, require
from scalar_cases import reference
import scale_proof as proof

# C# expression, actual MethodDef RID, and previous Decimal dispatch id.
OPS = {
    "Compare": ("decimal.Compare({0}, {1})", "0600039D", "0000000A"),
    "Equals": ("decimal.Equals({0}, {1})", "060003A4", "0000000B"),
    "op_Equality": ("({0}) == ({1})", "060003EF", "0000000B"),
    "op_Inequality": ("({0}) != ({1})", "060003F0", "0000000C"),
    "op_LessThanOrEqual": ("({0}) <= ({1})", "060003F2", "0000000E"),
    "op_GreaterThanOrEqual": ("({0}) >= ({1})", "060003F4", "00000010"),
}

ORACLE = r"""
    static void Site(Type caller, string name, Type owner, string op, Type result) {
        var method = caller.GetMethod(name);
        var il = method.GetMethodBody().GetILAsByteArray();
        int i = il.Length - (caller == typeof(Entry) && result == typeof(bool) ? 9 : 6);
        if (il[i] != 0x28 || il[i+4] != 0x0a || il[^1] != 0x2a) throw new Exception(name);
        int raw = BitConverter.ToInt32(il, i+1);
        var target = (System.Reflection.MethodInfo)method.Module.ResolveMethod(raw);
        if (!target.IsStatic || target.DeclaringType != owner || target.Name != op ||
            target.ReturnType != result || target.GetParameters().Length != 2 ||
            Array.Exists(target.GetParameters(), p => p.ParameterType != typeof(decimal)))
            throw new Exception(name);
        Console.Error.WriteLine($"{name}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                                $"{target.MetadataToken:X8}\t{owner.FullName}::{op}");
    }
    static void Row(string name, Converter<int,int> f, Type owner, string op, Type result) {
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(values, f)));
        Site(typeof(Entry), name, owner, op, result);
    }
    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(decimal).Assembly.Location);
"""


def prepare(out):
    groups = {name[4:]: pairs for name, (_, pairs) in operands().items() if name.startswith("Less")}
    require(len(groups) == 30, "operand matrix drift")
    wrappers = ["public static class Bridge {"]
    entries = ["using System;", "public static class Entry {"]
    checks, cases = [], {}
    for op, (expr, token, _) in OPS.items():
        result = "int" if op == "Compare" else "bool"
        wrapper = "Wrap" + op
        wrappers.append(f"    public static {result} {wrapper}(decimal a, decimal b) => {expr.format('a', 'b')};")
        checks.append(f'        Site(typeof(Bridge), "{wrapper}", typeof(decimal), "{op}", typeof({result}));')
        for label, pairs in groups.items():
            left, right = map(choose, zip(*pairs))
            for foreign in (False, True):
                name = ("Foreign" if foreign else "Direct") + op + label
                cases[name] = op, pairs
                owner, target = ("Bridge", wrapper) if foreign else ("decimal", op)
                body = f"Bridge.{wrapper}({left}, {right})" if foreign else expr.format(left, right)
                if result == "bool":
                    body += " ? 1 : 0"
                entries.append(f"    public static int {name}(int x) => {body};")
                checks.append(f'        Row(nameof({name}), {name}, typeof({owner}), "{target}", typeof({result}));')
    bridge = build(out / "bridge", "RelationBridge", "\n".join([*wrappers, "}"]), PROJECT)
    caller = build(out / "caller", "DecimalRelations", "\n".join([*entries, ORACLE, *checks, "    }", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT + reference("RelationBridge", "bridge"))
    require(digest(caller.with_name(bridge.name)) == digest(bridge), "different oracle bridge")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            check=True, timeout=90, capture_output=True)
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    return caller, bridge, cases


def inputs(out, cases, ops):
    core, *records = (out / "sites.tsv").read_text(encoding="utf-8").splitlines()
    require(digest(Path(core)) == CORE, "wrong .NET runtime")
    sites = {k: row for k, *row in (s.split("\t") for s in records)}
    rows = proof.rows(out / "oracle.tsv")
    require(len(records) == len(sites) == len(cases) + len(ops) and len(cases) == len(rows) == 60 * len(ops)
            and [r[1] for r in rows if len(r) == 7 and r[0] == "Entry"] == list(cases), "case inventory")
    for name, (op, _) in cases.items():
        site = "Wrap" + op if name.startswith("Foreign") else name
        if site != name:
            require(sites[name][3:] == [sites[site][0], "Bridge::" + site], name + " wrapper")
        require(sites[site][3:] == [ops[op][1], "System.Decimal::" + op], name + " definition")
    return sites, {r[1]: list(map(int, r[2:])) for r in rows}


def managed_paths(events, selected, cases, sites, caller_hash, bridge_hash, meta, ops, offset):
    frames = list(proof.parse_events(events))
    require(len(frames) == len(selected) * len(INPUTS), "missing root frames")
    hits = Counter()
    for frame, (name, i) in zip(frames, ((n, i) for n in selected for i in range(len(INPUTS)))):
        op, pairs = cases[name]
        entry, site, source = "Entry::" + name, sites[name], caller_hash
        if name.startswith("Foreign"):
            require(isinstance(frame, proof.LinkedFrame) and frame.outcome == "return" and
                    frame.row == (entry, source, *site[:3], bridge_hash, *site[3:]) and
                    len(frame.children) == 1, name + " wrong wrapper")
            frame, site, source = frame.children[0], sites["Wrap" + op], bridge_hash
        require(isinstance(frame, proof.LinkedFrame) and frame.outcome == "return" and
                frame.row == (entry, source, *site[:3], CORE, *site[3:]) and
                len(frame.children) == 1, name + " wrong CoreLib operation")
        common = frame.children[0]
        require(common.row == (entry, CORE, ops[op][1], offset, "06000473", CORE, "06000473",
                               "System.Decimal+DecCalc::VarDecCmp"), name + " missing original comparison")
        # The locked implementations share the comparison subtree with Decimal.op_LessThan.
        expected = proof.comparison(0x12, *map(proof.number, pairs[i]), Counter()).children[0]
        proof.inspect_node(meta, common, expected, entry, f"{name}/{INPUTS[i]}", hits, root=True)
    return sum(n for (token, _, outcome), n in hits.items() if token == "06000473" and outcome == "return")


def check_phase(out, hosts, fx, phase, caller, bridge, cases, sites, rows, meta, ops, offset, source):
    facade, core = [fx / name for name in IMAGES]
    direct = {name: row for name, row in rows.items() if name.startswith("Direct")}
    foreign = {name: row for name, row in rows.items() if name.startswith("Foreign")}
    sample = {name: row for name, row in direct.items() if name.endswith("Edges")}
    require(len(direct) == len(foreign) == 30 * len(ops) and len(sample) == len(ops), "wrong group sizes")
    jobs = [("direct", [facade, core], direct, "legacy" if phase == "baseline" else "managed"),
            ("foreign", [bridge, facade, core], foreign, "reject" if phase == "baseline" else "managed"),
            ("missing", [], sample, "reject" if phase == "removed" else "legacy")]
    if phase == "removed":
        jobs.extend([("no-core", [facade], sample, "reject"), ("no-facade", [core], sample, "reject"),
                     ("restored", [core, facade], sample, "managed")])
    results = []
    files = [source, Path(__file__), caller, bridge, facade, core, out / "sites.tsv", out / "oracle.tsv",
             hosts / "bcl_audit_host.exe", hosts / "priority_plain.exe"]
    hashes = {p: digest(p) for p in files}
    (out / (phase + ".sha256")).write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    for label, images, selected, route in jobs:
        observed, trace, managed = invoke(hosts, out, phase + "-" + label, images, caller, selected)
        events = proof.rows(managed)
        for name, expected in selected.items():
            require([observed[name, x] for x in INPUTS] == answers(name, expected, route),
                    f"{phase} {label} {name}: output or status")
            if route == "reject":
                continue
            entry = "Entry::" + name
            token, site, operand, target, owner = sites[name]
            calls = [row for row in trace if row[1] == site and row[4:] == [entry, token]]
            call = [entry, site, "28", operand, entry, token]
            legacy = [entry, site, "100C7", ops[cases[name][0]][2], entry, token]
            linked = [owner, site, "20000", target, entry, token]
            require(calls == [call, legacy if route == "legacy" else linked] * len(INPUTS),
                    f"{phase} {label} {name}: dispatch mismatch")
        count = len(selected) * len(INPUTS)
        if route == "managed":
            require(not any(row[2] == "100C7" and row[3] in {v[2] for v in ops.values()} for row in trace),
                    "legacy dispatch in managed group")
            require(managed_paths(events, selected, cases, sites, hashes[caller], hashes[bridge], meta, ops, offset) == count,
                    "missing VarDecCmp returns")
        else:
            require(not events and (route == "legacy" or not trace), label + " unexpected execution")
        results.append((phase, label, route, count, len(events)))
        print("PASS", *results[-1], flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")
    return results


def verify(args, fixture, ops, offset, source):
    fx, out = args.runtime.resolve(), args.out.resolve()
    require(not out.is_relative_to(fx), "do not write to runtime")
    require(all(digest(fx / name) == h for name, h in IMAGES.items()), "runtime drift")
    out.mkdir(parents=True)
    proof.imports(ROOT)
    caller, bridge, cases = fixture(out)
    sites, rows = inputs(out, cases, ops)
    meta = metadata(out, caller, fx / "System.Private.CoreLib.dll")
    summary = []
    for phase, hosts in [("baseline", args.before), ("prefer", args.prefer), ("removed", args.hosts)]:
        if hosts:
            summary.extend(check_phase(out, hosts.resolve(), fx, phase, caller, bridge, cases, sites, rows, meta, ops, offset, source))
    if args.prefer:
        for label in ("direct", "foreign"):
            for suffix in ("results", "managed", "dispatch"):
                path = f"-{label}.{suffix}.tsv"
                require((out / ("prefer" + path)).read_bytes() == (out / ("removed" + path)).read_bytes(),
                        "retirement changed " + path)
    table(out / "relations.tsv", "phase label route rows_per_host managed_events", summary)


def arguments(doc):
    parser = argparse.ArgumentParser(description=doc)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    parser.add_argument("--prefer", type=Path)
    return parser.parse_args()


if __name__ == "__main__":
    verify(arguments(__doc__), prepare, OPS, "IL_0004", Path(__file__))
