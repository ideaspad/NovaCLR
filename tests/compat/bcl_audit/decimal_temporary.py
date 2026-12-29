"""TASK-028 cross-image Decimal locals used as temporary readonly receivers.

python -B tests/compat/bcl_audit/decimal_temporary.py --hosts HOSTS --runtime FX --out NEW
Windows x64, .NET 10.0.14, SDK 10.0.403. Any result or execution-path mismatch fails.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import IMAGES, INPUTS, PROJECT, digest, invoke
from decimal_compare import metadata, operands
from decimal_receiver import OPS, ORACLE
from decimal_relations import check_phase, inputs
from external_cases import build
from math_cases import choose
from migration import ROOT, require
from scalar_cases import reference
import scale_proof as proof


BRIDGE = """
public static class Bridge
{
    public static int WrapCompareTo(decimal a, decimal b)
    {
        decimal copy = a;
        a = b;
        return copy.CompareTo(a);
    }

    public static bool WrapEquals(decimal a, decimal b)
    {
        decimal copy = a;
        a = b;
        return copy.Equals(a);
    }
}
"""


def prepare(out):
    groups = {name[4:]: pairs for name, (_, pairs) in operands().items() if name.startswith("Less")}
    require(len(groups) == 30, "operand matrix drift")
    entries = ["using System;", "public static class Entry {"]
    checks, cases = [], {}
    for op, (result, _, _, body) in OPS.items():
        wrapper = "Wrap" + op
        checks.append(f'        Site(typeof(Bridge), "{wrapper}", typeof(decimal), "{op}", typeof({result}), "{body}");')
        for label, pairs in groups.items():
            left, right = map(choose, zip(*pairs))
            for foreign in (False, True):
                name = ("Foreign" if foreign else "Direct") + op + label
                cases[name] = op, pairs
                owner, target = ("Bridge", wrapper) if foreign else ("decimal", op)
                expr = f"Bridge.{wrapper}(a,b)" if foreign else f"a.{op}(b)"
                if result == "bool":
                    expr += " ? 1 : 0"
                entries.append(f"public static int {name}(int x) {{ decimal a={left}, b={right}; return {expr}; }}")
                checks.append(f'Row(nameof({name}), {name}, typeof({owner}), "{target}", typeof({result}), "{body}");')
    bridge = build(out / "bridge", "TemporaryBridge", BRIDGE, PROJECT)
    caller = build(out / "caller", "DecimalTemporary", "\n".join([*entries, ORACLE, *checks, "    }", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT + reference("TemporaryBridge", "bridge"))
    require(digest(caller.with_name(bridge.name)) == digest(bridge), "different oracle bridge")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            check=True, timeout=90, capture_output=True)
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    return caller, bridge, cases


def invalid_bridges(bridge, sites):
    original = bridge.read_bytes()
    unassigned = bytearray(original)
    escape = bytearray(original)
    for op in OPS:
        _, il, raw, _, _ = sites["Wrap" + op]
        # Require the SDK to copy a, replace a with b, then load the local
        # address before calling the independently resolved Decimal method.
        code = bytes.fromhex("02 0A 03 10 00 12 00 02 28") + int(raw, 16).to_bytes(4, "little") + b"\x2a"
        require(il == "IL_0008" and original.count(code) == 1, "unexpected receiver IL")
        start = original.index(code)
        require(start >= 12 and original[start-12:start-10] == b"\x13\x30" and
                int.from_bytes(original[start-8:start-4], "little") == len(code), "method header")
        unassigned[start-12] &= ~0x10  # Clear InitLocals.
        unassigned[start+1] = 0x26  # Pop instead of stloc.0.
        escape[start+7:start+13] = bytes(6)  # Ret directly with a Decimal& on the stack.
    return {"unassigned": (unassigned, "IL_0005"), "escape": (escape, "IL_000D")}


def rejected(out, hosts, label, images, caller, selected, sites, il):
    actual, trace, managed = invoke(hosts, out, label, images, caller, selected)
    require(not trace and not managed.read_bytes(), label + " unexpected execution")
    log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
    for name in selected:
        require(all(actual[name, x] == (-2147483648, 3) for x in INPUTS), label + " status or sentinel")
    for op in OPS:
        token = sites["Wrap" + op][0]
        count = sum(name.startswith("Foreign" + op) for name in selected) * len(INPUTS)
        require(count and log.count(f"0x{token} {il}:") == count, label + " invalid rejection site")
    print("PASS", label, len(selected) * len(INPUTS), "rows per host, status 3 at", il, flush=True)


def verify(args):
    out, fx, hosts = args.out.resolve(), args.runtime.resolve(), args.hosts.resolve()
    require(not out.is_relative_to(fx) and all(digest(fx / f) == h for f, h in IMAGES.items()), "runtime")
    out.mkdir(parents=True)
    proof.imports(ROOT)
    caller, bridge, cases = prepare(out)
    sites, rows = inputs(out, cases, OPS)
    variants = invalid_bridges(bridge, sites)
    facade, core = [fx / name for name in IMAGES]
    meta = metadata(out, caller, core)
    foreign = {n: row for n, row in rows.items() if n.startswith("Foreign")}
    require(len(foreign) == 60, "matrix")
    if args.before:
        before = args.before.resolve()
        files = [before / name for name in ("priority_plain.exe", "bcl_audit_host.exe")]
        (out / "baseline.sha256").write_text("".join(f"{digest(f)}  {f}\n" for f in files), encoding="utf-8")
        rejected(out, before, "baseline", [bridge, facade, core], caller, foreign, sites, "IL_0005")
    check_phase(out, hosts, fx, "removed", caller, bridge, cases, sites, rows, meta, OPS, "IL_0003", Path(__file__))
    edges = {name: row for name, row in foreign.items() if name.endswith("Edges")}
    for label, (data, il) in variants.items():
        path = out / (label + ".dll")
        path.write_bytes(data)
        rejected(out, hosts, label, [path, facade, core], caller, edges, sites, il)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    verify(parser.parse_args())
