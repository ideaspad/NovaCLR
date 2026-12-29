"""Decimal comparisons on ordinary object fields with a live, mutable receiver."""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, answers, digest, invoke
from decimal_compare import metadata
from decimal_receiver import OPS
from external_cases import build
from migration import ROOT, require
import scale_proof as proof

SOURCE = r"""
using System;
public sealed class Holder {
    public decimal Spare;
    public decimal Amount;
}
public static class Entry {
    static decimal Assign(Holder item, int x) {
        item.Amount = new decimal(x);
        return new decimal(x);
    }
    public static int Compare(int x) {
        var item = new Holder { Spare = 9m, Amount = new decimal(x) };
        return item.Amount.CompareTo(0m);
    }
    public static int Equal(int x) {
        var item = new Holder { Spare = new decimal(x), Amount = 1.00m };
        return item.Amount.Equals(new decimal(x)) ? 1 : 0;
    }
    public static int AfterWrite(int x) {
        var item = new Holder { Amount = 2m };
        return item.Amount.CompareTo(Assign(item, x));
    }
    public static int AfterAlias(int x) {
        var item = new Holder { Amount = -2m };
        var alias = item;
        int same = item.Amount.Equals(Assign(alias, x)) ? 100 : 0;
        return same + item.Amount.CompareTo(0m);
    }
    public static int Empty(int x) {
        var item = new Holder();
        return item.Amount.CompareTo(new decimal(x));
    }
    static decimal Collect(int x) {
        GC.Collect();
        return new decimal(x);
    }
    public static int Root(int x) {
        return new Holder { Amount = 1.00m }.Amount.CompareTo(Collect(x));
    }
    static Holder saved;
    public static int Across(int x) {
        if (x == 0) saved = new Holder { Amount = new decimal(1234567,-1,42,true,27) };
        int[] words = decimal.GetBits(saved.Amount);
        if (words[0] != 1234567 || words[1] != -1 || words[2] != 42 ||
            words[3] != unchecked((int)0x801B0000)) return 777;
        return saved.Amount.CompareTo(new decimal(x));
    }
    public static decimal Blocked;
    public static int StaticField(int x) {
        Blocked = new decimal(x);
        return Blocked.CompareTo(1m);
    }
    public static int Null(int x) {
        Holder item = null;
        try { return item.Amount.CompareTo(new decimal(x)); }
        catch (NullReferenceException) { return 7; }
    }
    static void Row(Converter<int,int> test) {
        int[] inputs = [0,1,-1,int.MinValue,int.MaxValue];
        var m = test.Method;
        Console.WriteLine("Entry\t" + m.Name + "\t" + string.Join("\t", Array.ConvertAll(inputs, test)));
        var il = m.GetMethodBody().GetILAsByteArray();
        int field = typeof(Holder).GetField("Amount").MetadataToken;
        bool borrowed = false;
        for (int i=0; i+4<il.Length; ++i) {
            int token = BitConverter.ToInt32(il, i+1);
            if (il[i] == 0x7C && token == field) borrowed = true;
            if (il[i] != 0x28 || il[i+4] != 0x0A) continue;
            var target = m.Module.ResolveMethod(token);
            if (target.DeclaringType != typeof(decimal) || target.IsStatic ||
                (target.Name != "CompareTo" && target.Name != "Equals")) continue;
            if (!borrowed || target.GetParameters().Length != 1 ||
                target.GetParameters()[0].ParameterType != typeof(decimal)) throw new Exception(m.Name);
            Console.Error.WriteLine($"{m.Name}\t{m.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                                    $"{target.MetadataToken:X8}\t{target.Name}");
            borrowed = false;
        }
    }
    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(decimal).Assembly.Location);
        int[] xs = [0,1,-1,int.MinValue,int.MaxValue];
        Console.WriteLine("Entry\tStaticField\t" + string.Join("\t", Array.ConvertAll(xs, StaticField)));
        Row(Compare); Row(Equal); Row(AfterWrite); Row(AfterAlias);
        Row(Empty); Row(Root); Row(Across); Row(Null);
    }
}
"""


def prepare(out, assembly, source):
    caller = build(out / "caller", assembly, source, "<OutputType>Exe</OutputType>" + PROJECT)
    p = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                       capture_output=True, check=True, timeout=90)
    (out / "sites.tsv").write_bytes(p.stderr)
    (out / "oracle.tsv").write_bytes(p.stdout)
    return caller


def operands(name, x):
    # Expected branch paths use the value at the call, after argument side effects.
    n = f"{x}m"
    return {
        "Compare": [("CompareTo", n, "0m")],
        "Equal": [("Equals", "1.00m", n)],
        "AfterWrite": [("CompareTo", n, n)],
        "AfterAlias": [("Equals", n, n), ("CompareTo", n, "0m")],
        "Empty": [("CompareTo", "0m", n)],
        "Root": [("CompareTo", "1.00m", n)],
        "Across": [("CompareTo", "new decimal(1234567,-1,42,true,27)", n)],
        "Null": [("CompareTo", "0m", n)],
    }[name]


def inspect(caller, rows, sites, events, trace, meta, values, faults):
    frames = iter(proof.parse_events(events))
    source = digest(caller)
    hits = Counter()
    for name in rows:
        entry = "Entry::" + name
        for x in INPUTS:
            for site, (op, left, right) in zip(sites[name], values(name, x), strict=True):
                method, il, raw, token, actual = site
                require(actual == op and token == OPS[op][1], "wrong target " + name)
                if name in faults:
                    continue
                target = "System.Decimal::" + op
                frame = next(frames)
                require(isinstance(frame, proof.LinkedFrame) and frame.outcome == "return" and
                        frame.row == (entry, source, method, il, raw, CORE, token, target) and
                        len(frame.children) == 1, "wrong managed operation " + name)
                common = frame.children[0]
                require(common.row == (entry, CORE, token, "IL_0003", "06000473", CORE, "06000473",
                                       "System.Decimal+DecCalc::VarDecCmp"), "missing VarDecCmp " + name)
                node = proof.comparison(0x12, proof.number(left), proof.number(right), Counter()).children[0]
                proof.inspect_node(meta, common, node, entry, f"{name}/{x}", hits, root=True)
        for method, il, raw, token, op in sites[name]:
            calls = [row for row in trace if row[1] == il and row[4:] == [entry, method]]
            expected = [[entry, il, "28", raw, entry, method],
                        ["System.Decimal::" + op, il, "20000", token, entry, method]]
            require(calls == ([] if name in faults else expected * len(INPUTS)), "wrong dispatch " + name)
    require(next(frames, None) is None, "extra managed roots")
    require(not any(r[2] == "100C7" and r[3] in {op[2] for op in OPS.values()} for r in trace),
            "retired Decimal operations")


def verify(args, *, assembly="DecimalField", source=SOURCE, values=operands,
           faults=("Null",), count=8, label_name="fields", script=__file__):
    out, fx = args.out.resolve(), args.runtime.resolve()
    require(not out.is_relative_to(fx) and all(digest(fx / k) == v for k, v in IMAGES.items()), "runtime")
    out.mkdir(parents=True)
    proof.imports(ROOT)
    caller = prepare(out, assembly, source)
    fac, core = (fx / k for k in IMAGES)
    meta = metadata(out, caller, core)
    records = proof.rows(out / "oracle.tsv")
    require(len(records) == count + 1 and all(r[0] == "Entry" and len(r) == 7 for r in records), "invalid oracle")
    rows = {r[1]: list(map(int, r[2:])) for r in records}
    static = {"StaticField": rows.pop("StaticField")}
    origin, *lines = (out / "sites.tsv").read_text(encoding="utf-8").splitlines()
    require(digest(Path(origin)) == CORE and len(lines) == count + 1, "oracle sites")
    sites = defaultdict(list)
    for line in lines:
        key, *row = line.split("\t")
        sites[key].append(row)
    require(len(sites) == len(rows) == count and sites.keys() == rows.keys(), "site inventory")
    jobs = [(label_name, args.hosts, [fac, core], rows, True),
            ("static", args.hosts, [fac, core], static, False),
            ("missing", args.hosts, [], {"Compare": rows["Compare"]}, False)]
    if args.before:
        jobs.insert(0, ("baseline", args.before, [fac, core], rows, False))
    files = [Path(__file__), Path(script), caller, core, fac, out / "sites.tsv", out / "oracle.tsv"]
    for hosts in (args.hosts, args.before):
        if hosts:
            files.extend(hosts.resolve() / (name + ".exe") for name in ("priority_plain", "bcl_audit_host"))
    hashes = {p: digest(p) for p in files}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    for label, hosts, images, selected, positive in jobs:
        actual, trace, managed = invoke(hosts.resolve(), out, label, images, caller, selected)
        events = proof.rows(managed)
        for name, expected in selected.items():
            wanted = answers(name, expected, "managed" if positive else "reject")
            require([actual[name, x] for x in INPUTS] == wanted, f"{label}/{name} results or status")
        if positive:
            inspect(caller, rows, sites, events, trace, meta, values, faults)
        else:
            require(not events and not trace, "unexpected execution " + label)
        print("PASS", label, len(selected) * len(INPUTS), "rows per host", len(events), "events", flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    verify(parser.parse_args())
