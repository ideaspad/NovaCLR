"""Exercise Decimal object comparisons and Scale on live fields and array slots.

Use --hosts DIR --runtime FX --out FRESH. The right operand may update
the receiver through an alias or trigger collection before the managed call.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import IMAGES, INPUTS, PROJECT, answers, digest, invoke
from decimal_object import OPS, ORACLE, managed_trace
from external_cases import build
from migration import ROOT, require
import scale_proof as proof


HEADER = r"""
using System;
public sealed class Item { public decimal Amount; }
public static class Entry {
    static decimal Set(Item alias, int x) {
        alias.Amount = new decimal(x);
        return new decimal(x);
    }
    static decimal Set(decimal[] alias, int x) {
        alias[0] = new decimal(x);
        return new decimal(x);
    }
    static decimal Collect(int x) {
        GC.Collect();
        return new decimal(x);
    }
"""


def prepare(out):
    entries, checks, cases = [HEADER], [], {}
    value = "new decimal(x,-1,2,x<0,27)"
    forms = [("Field", f"var a = new Item {{Amount={value}}};", "a.Amount"),
             ("Array", f"var a = new decimal[] {{{value}}};", "a[0]")]
    for kind, setup, receiver in forms:
        for op in OPS:
            for label, argument in (("Value", "new decimal(x)"), ("Alias", "Set(a, x)"),
                                    ("Root", "Collect(x)"), ("Null", "null")):
                name = kind + op.removeprefix("get_") + label
                if op == "get_Scale":
                    if label != "Value":
                        continue
                    expr = receiver + ".Scale"
                else:
                    expr = f"{receiver}.{op}((object)({argument}))"
                    if op == "Equals":
                        expr += " ? 1 : 0"
                token, _, result, body = OPS[op]
                entries.append(f"    public static int {name}(int x) {{ {setup} return {expr}; }}")
                checks.append(f'        Check(nameof({name}), {name}, "{op}", typeof({result}), 0x{token}, "{body}");')
                cases[name] = op, "scalar" if op == "get_Scale" or label == "Null" else "compare"
    caller = build(out / "caller", "DecimalBorrow", "\n".join([*entries, ORACLE, *checks, "    }", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            check=True, capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    selected = {n: list(map(int, row)) for owner, n, *row in proof.rows(out / "oracle.tsv") if owner == "Entry"}
    sites = {n: tuple(row) for n, *row in proof.rows(out / "sites.tsv")}
    require(list(selected) == list(sites) == list(cases), "missing site or reference answer")
    return caller, selected, sites, cases


def verify(args):
    proof.imports(ROOT)
    out, fx = args.out.resolve(), args.runtime.resolve()
    require(not out.exists() and not out.is_relative_to(fx), "need a fresh output directory")
    require(all(digest(fx / name) == h for name, h in IMAGES.items()), "runtime drift")
    out.mkdir(parents=True)
    caller, selected, sites, cases = prepare(out)
    images = [fx / name for name in IMAGES]
    actual, dispatch, managed = invoke(args.hosts, out, "borrow", images, caller, selected)
    for n, row in selected.items():
        require([actual[n, x] for x in INPUTS] == answers(n, row, "managed"), "wrong borrow result for " + n)
    require(not any(d[2] == "100C7" and d[3] in {v[1] for v in OPS.values()} for d in dispatch), "native fallback")
    print("PASS", len(selected) * len(INPUTS), "rows per host",
          dict(managed_trace(managed, caller, selected, sites, cases)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    verify(parser.parse_args())
