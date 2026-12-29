"""Reproduce the Span constructor regression while checking direct Decimal receivers.

Use --hosts DIR --runtime FX --out FRESH. Optional --broken DIR checks the
first failing build independently. A normal run needs no historical build.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, answers, digest, invoke
from decimal_object import OPS, ORACLE, managed_trace
from external_cases import build
from migration import ROOT, require
import scale_proof as proof


def prepare(out):
    entries, checks, expected, paths = ["using System;", "public static class Entry {"], [], {}, {}
    for read_only in (False, True):
        owner, ctor, getter = ("ReadOnlySpan", "06001CD8", "06001CDA") if read_only else (
            "Span", "06001E78", "06001E7A")
        for second in (False, True):
            pos, operand = ("IL_0021", "1, 4") if second else ("IL_0023", "1")
            method = f"0600{((0x1CE9 if read_only else 0x1E8B) + int(second)):04X}"
            for op in OPS:
                name = owner + ("Range" if second else "Start") + op.removeprefix("get_")
                sig = f"public static int {name}(int x)"
                lines = ["Span<byte> data = new byte[8];", f"{owner}<byte> v = data;",
                         f"var piece = v.Slice({operand});", "int count = piece.Length;"]
                if op == "get_Scale":
                    lines.append("return new decimal(x,0,0,false,(byte)count).Scale;")
                else:
                    result = " ? 1 : 0" if op == "Equals" else ""
                    lines.append(f"decimal a = new decimal(x); return a.{op}((object)new decimal(count)){result};")
                entries.append("    " + sig + " { " + " ".join(lines) + " }")
                token, _, result, body = OPS[op]
                checks.append(f'        Check(nameof({name}), {name}, "{op}", typeof({result}), 0x{token}, "{body}");')
                expected[name] = op, "scalar" if op == "get_Scale" else "compare"
                paths[name] = method, ctor, pos, getter, "System." + owner + "`1"
    caller = build(out / "caller", "MixedReceivers", "\n".join([*entries, ORACLE, *checks, "    }", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            check=True, capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    selected = {n: list(map(int, row)) for owner, n, *row in proof.rows(out / "oracle.tsv") if owner == "Entry"}
    sites = {n: tuple(row) for n, *row in proof.rows(out / "sites.tsv")}
    require(list(selected) == list(sites) == list(expected), "missing site or reference answer")
    return caller, selected, sites, expected, paths


def verify(args):
    proof.imports(ROOT)
    out, fx = args.out.resolve(), args.runtime.resolve()
    require(not out.exists() and not out.is_relative_to(fx), "need a fresh output directory")
    require(all(digest(fx / name) == h for name, h in IMAGES.items()), "runtime drift")
    out.mkdir(parents=True)
    caller, selected, sites, expected, paths = prepare(out)
    images = [fx / name for name in IMAGES]
    if args.broken:
        result, dispatch, managed = invoke(args.broken, out, "broken", images, caller, selected)
        for n, row in selected.items():
            require([result[n, x] for x in INPUTS] == answers(n, row, "reject"), "unreproduced failure " + n)
        log = (out / "broken.priority_plain.log").read_bytes()
        require(not dispatch and not managed.stat().st_size and
                log.count(b"invalid linked value receiver") == len(selected) * len(INPUTS),
                "different historical failure")
        print("REPRODUCED", len(selected) * len(INPUTS), "receiver rejections per host")
    result, dispatch, managed = invoke(args.hosts, out, "fixed", images, caller, selected)
    for n, row in selected.items():
        require([result[n, x] for x in INPUTS] == answers(n, row, "managed"), "wrong receiver result " + n)
    require(not any(d[2] == "100C7" and d[3] in {v[1] for v in OPS.values()} for d in dispatch), "native fallback")
    counts = managed_trace(managed, caller, selected, sites, expected)
    roots = list(proof.parse_events(proof.rows(managed)))
    require(len(roots) == len(selected) * len(INPUTS) * 3, "expected Slice, Length and Decimal")
    for index, name in enumerate(n for n in selected for _ in INPUTS):
        method, ctor, pos, getter, owner = paths[name]
        span, length, decimal = roots[index * 3:index * 3 + 3]
        require(span.row[5:] == (CORE, method, owner + "::Slice") and span.outcome == "return" and
                length.row[5:] == (CORE, getter, owner + "::get_Length") and length.outcome == "return" and
                span.row[:3] == length.row[:3] == decimal.row[:3], name + " wrong caller or slice")
        require(len(span.children) == 2 and span.children[0].row[6] == "06008364" and
                span.children[0].event == "service", name + " missing Unsafe.Add")
        child = span.children[1]
        require(child.row[1:4] == (CORE, method, pos) and child.row[5:] == (CORE, ctor, owner + "::.ctor") and
                child.outcome == "return" and not child.children, name + " wrong span constructor")
    print("PASS", len(selected) * len(INPUTS), "mixed receiver rows per host", dict(counts))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out", "broken"):
        parser.add_argument("--" + key, type=Path, required=key != "broken")
    verify(parser.parse_args())
