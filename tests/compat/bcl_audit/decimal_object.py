"""Check direct Decimal object comparisons and Scale on .NET 10.0.14 x64.

Use --hosts DIR --runtime FX --out NEW. Optional --before and --prefer exercise
the historical and intermediate hosts with the exact same newly built DLL.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from math_cases import choose
from migration import ROOT, require
import scale_proof as proof


OPS = {
    "get_Scale": ("06000399", "00000008", "byte", "027B2C0200041F1063D22A"),
    "Equals": ("060003A1", "0000003C", "bool", "0375810000022C1303A5810000020A021200287304000616FE012A162A"),
    "CompareTo": ("0600039E", "0000003D", "int",
                  "032D02172A0375810000022D0B28DE1F000673870C00067A03A5810000020A02120028730400062A"),
}
ORACLE = r"""
    static void Check(string name, Converter<int,int> f, string op, Type result, int rid, string body) {
        var method = typeof(Entry).GetMethod(name);
        var il = method.GetMethodBody().GetILAsByteArray();
        int count = 0;
        for (int i = 0; i + 4 < il.Length; ++i) {
            if (il[i] != 0x28 || il[i+4] != 0x0A) continue;
            int raw = BitConverter.ToInt32(il, i+1);
            var m = method.Module.ResolveMethod(raw) as System.Reflection.MethodInfo;
            if (m == null || m.DeclaringType != typeof(decimal) || m.Name != op) continue;
            var args = m.GetParameters();
            if (m.IsStatic || m.MetadataToken != rid || m.ReturnType != result ||
                (op == "get_Scale" ? args.Length != 0 : args.Length != 1 || args[0].ParameterType != typeof(object)) ||
                Convert.ToHexString(m.GetMethodBody().GetILAsByteArray()) != body)
                throw new Exception(name);
            Console.Error.WriteLine($"{name}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t{rid:X8}\tSystem.Decimal::{op}");
            count++;
        }
        if (count != 1) throw new Exception(name);
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(values, f)));
    }
    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
"""


def prepare(out):
    entries, checks, cases = ["using System;", "public static class Entry {"], [], {}

    def add(name, op, code, path):
        token, _, result, body = OPS[op]
        entries.append(f"    public static int {name}(int x) {{ {code} }}")
        checks.append(f'        Check(nameof({name}), {name}, "{op}", typeof({result}), 0x{token}, "{body}");')
        cases[name] = op, path

    left = choose(["default(decimal)", "new decimal(1000,0,0,false,3)",
                   "new decimal(0,0,0,true,28)", "new decimal(-1,-1,-1,true,0)",
                   "new decimal(-1,-1,-1,false,27)"])
    right = choose(["new decimal(0,0,0,true,3)", "new decimal(1)", "new decimal(1,0,0,true,28)",
                    "new decimal(-1,-1,-1,true,28)", "new decimal(-1,-1,-1,false,28)"])
    add("ScaleWords", "get_Scale", f"decimal a={left}; return a.Scale;", "scalar")
    add("ScaleTemporary", "get_Scale", "return new decimal(x,0,0,x<0,28).Scale;", "scalar")
    for op in ("Equals", "CompareTo"):
        fmt = " ? 1 : 0" if op == "Equals" else ""
        for label, expr in (("Wide", right), ("Zero", "default(decimal)"), ("Self", "a"),
                            ("Negative", "new decimal(-1)"), ("Null", "null"),
                            ("Integer", "x"), ("String", '"decimal"')):
            code = f"decimal a={left}; return a.{op}((object)({expr})){fmt};"
            wrong = label in ("Integer", "String")
            if op == "CompareTo" and wrong:
                caught = "try { " + code + " } catch (ArgumentException e) { "
                for detail, body in (("HResult", "e.HResult"), ("Length", "e.Message.Length"),
                                     ("Identity", "e.ParamName == null && e.InnerException == null && "
                                      "e.GetBaseException() == e ? 1 : 0")):
                    add(op + label + detail, op, caught + "return " + body + "; }", "throw")
                if label == "Integer":
                    for start in range(0, 50, 5):
                        offset = choose([str(start + i) for i in range(5)])
                        chars = f"int i={offset}; string s=e.Message; return i < s.Length ? s[i] : -1; }}"
                        add(op + label + f"Char{start}", op, caught + chars, "throw")
            else:
                add(op + label, op, code, "scalar" if wrong or label == "Null" else "compare")
    source = "\n".join([*entries, ORACLE, *checks, "    }", "}"])
    caller = build(out / "caller", "DecimalObject", source, "<OutputType>Exe</OutputType>" + PROJECT)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            check=True, capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    selected = {n: list(map(int, row)) for owner, n, *row in proof.rows(out / "oracle.tsv") if owner == "Entry"}
    sites = {n: tuple(row) for n, *row in proof.rows(out / "sites.tsv")}
    require(list(selected) == list(sites) == list(cases), "missing site or reference answer")
    require(all(len(v) == len(INPUTS) for v in selected.values()), "wrong oracle length")
    require(all(0 < v < 50 for v in selected["CompareToIntegerLength"]), "incomplete message coverage")
    return caller, selected, sites, cases


def managed_trace(path, caller, selected, sites, cases):
    client = digest(caller)
    frames = list(proof.parse_events(proof.rows(path)))
    roots = [frame for frame in frames if frame.row[6] in {v[0] for v in OPS.values()}]
    expected = [name for name in selected for _ in INPUTS]
    require(len(roots) == len(expected), "missing or repeated direct call")
    counts = Counter()
    for name, frame in zip(expected, roots):
        op, action = cases[name]
        entry, site = "Entry::" + name, sites[name]
        require(isinstance(frame, proof.LinkedFrame) and frame.row == (entry, client, *site[:3], CORE, *site[3:]),
                name + " incorrect root or caller")
        counts[op] += 1
        if action == "throw":
            require(frame.outcome == "unwind", name + " missing unwind")
            events = [(e.row[2], e.row[3], e.row[6], e.event) for e in frame.events()][1:-1]
            require(events == [("0600039E", "IL_000D", "06001FDE", "enter"),
                               ("06001FDE", "IL_0005", "06001F56", "service"),
                               ("0600039E", "IL_000D", "06001FDE", "return"),
                               ("0600039E", "IL_0012", "06000C87", "service"),
                               ("0600039E", "IL_0017", "0600039E", "throw")], name + " wrong exception path")
        else:
            require(frame.outcome == "return" and len(frame.children) == int(action == "compare"),
                    name + " wrong comparison path")
            if action == "compare":
                child = frame.children[0]
                loc = "IL_0012" if op == "Equals" else "IL_0022"
                require(isinstance(child, proof.LinkedFrame) and child.outcome == "return" and
                        child.row == (entry, CORE, OPS[op][0], loc, "06000473", CORE, "06000473",
                                      "System.Decimal+DecCalc::VarDecCmp"), name + " missing VarDecCmp")
    return counts


def verify(args):
    proof.imports(ROOT)
    out, fx = args.out.resolve(), args.runtime.resolve()
    require(not out.exists() and not out.is_relative_to(fx), "need a fresh output directory")
    require(all(digest(fx / name) == h for name, h in IMAGES.items()), "runtime drift")
    out.mkdir(parents=True)
    caller, selected, sites, cases = prepare(out)
    images = [fx / name for name in IMAGES]
    legacy = {op[1] for op in OPS.values()}
    for phase, hosts in (("baseline", args.before), ("prefer", args.prefer), ("removed", args.hosts)):
        if not hosts:
            continue
        groups = [("loaded", images, selected, "legacy" if phase == "baseline" else "linked")]
        sample = {n: selected[n] for n in ("ScaleWords", "EqualsWide", "CompareToWide")}
        if phase == "prefer":
            groups.append(("missing", [], sample, "legacy"))
        if phase == "removed":
            groups.extend([("missing", [], sample, "reject"), ("facade", images[:1], sample, "reject"),
                           ("core", images[1:], sample, "reject"), ("reload", images[::-1], sample, "linked")])
        for label, loads, rows, route in groups:
            prefix = phase + "-" + label
            actual, dispatch, managed = invoke(hosts, out, prefix, loads, caller, rows)
            for n, values in rows.items():
                require([actual[n, x] for x in INPUTS] == answers(n, values, route), prefix + " wrong " + n)
            hits = [(d[0], d[1], d[3], d[5]) for d in dispatch if d[2] == "100C7" and d[3] in legacy]
            if route == "legacy":
                require(hits == [("Entry::" + n, sites[n][1], OPS[cases[n][0]][1], sites[n][0])
                                 for n in rows for _ in INPUTS], "baseline dispatch drift")
                require(not any(e[6] in {v[0] for v in OPS.values()} for e in proof.rows(managed)),
                        "unexpected original target in baseline")
            elif route == "reject":
                require(not dispatch and not managed.stat().st_size, "missing dependency dispatched")
            else:
                require(not hits, "native direct comparison or Scale")
                counts = managed_trace(managed, caller, rows, sites, cases)
                print(prefix, "original", dict(counts))
            print("PASS", prefix, len(rows) * len(INPUTS), "rows per host")
    if args.prefer:
        for suffix in ("managed.tsv", "dispatch.tsv", "results.tsv"):
            require((out / ("prefer-loaded." + suffix)).read_bytes() ==
                    (out / ("removed-loaded." + suffix)).read_bytes(), "native removal changed " + suffix)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out", "before", "prefer"):
        parser.add_argument("--" + key, type=Path, required=key not in ("before", "prefer"))
    verify(parser.parse_args())
