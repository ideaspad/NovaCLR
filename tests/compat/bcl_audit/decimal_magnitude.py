"""Exercise the original .NET 10.0.14 Decimal magnitude methods across assemblies.

Run from the checkout root with --hosts DIR --runtime FX --out NEW [--before OLD].
Requires the Decimal sign migration and the plain and audit hosts of each build.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, answers, digest, invoke
from decimal_compare import metadata
from decimal_sign_extrema import ORACLE, frame_at
from external_cases import build
from math_cases import choose
from migration import ROOT, require
from scalar_cases import reference
import scale_proof as proof


OPS = {"MaxMagnitude": ("06000435", "00000032"), "MinMagnitude": ("06000437", "00000033")}
LEFT = ["new decimal(0,0,0,true,28)", "1.0000m", "-42.000m",
        "new decimal(-1,-1,-1,true,0)", "-0.005m"]
RIGHT = ["0m", "-1.0m", "-42.0m", "1m", "new decimal(-1,-1,-1,false,28)"]


def prepare(out):
    bridge = ["public static class Bridge {"]
    entry = ["public static class Entry {"]
    checks, cases = [], {}
    for op in OPS:
        bridge.append(f"public static decimal {op}(decimal a, decimal b) => decimal.{op}(a, b);")
        checks.append(f'Site(typeof(Bridge), "{op}", typeof(decimal), "{op}", typeof(decimal), 2);')
        for prefix, owner in (("Direct", "decimal"), ("Foreign", "Bridge")):
            for word in range(4):
                name = f"{prefix}{op}{word}"
                cases[name] = op
                entry.append(f"public static int {name}(int x) {{ decimal a={choose(LEFT)}, b={choose(RIGHT)}; "
                             f"return decimal.GetBits({owner}.{op}(a,b))[{word}]; }}")
                checks.append(f'Row("{name}", {name}, typeof({owner}), "{op}", typeof(decimal), 2);')
    library = build(out / "bridge", "MagnitudeBridge", "\n".join([*bridge, "}"]), PROJECT)
    client = build(out / "caller", "MagnitudeClient", "\n".join(["using System;", *entry, ORACLE, *checks, "}", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT + reference("MagnitudeBridge", "bridge"))
    require(digest(client.with_name(library.name)) == digest(library), "bridge copy changed")
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", client],
                          capture_output=True, timeout=90, check=True)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    return client, library, cases


def inspect(children, entry, op, index, meta):
    # Both wrappers use Abs twice and a relational operator. Only a failed
    # relation reaches equality, and only a tie reads the original left sign.
    parent = OPS[op][0]
    left, right = [proof.number(values[index]) for values in (LEFT, RIGHT)]
    a, b = (abs(left[0]), left[1]), (abs(right[0]), right[1])
    maximum = op == "MaxMagnitude"
    compare = ("060003F3", "op_GreaterThan") if maximum else ("060003F1", "op_LessThan")
    path = [("IL_0001", "06000420", "Abs"), ("IL_0008", "06000420", "Abs"), ("IL_0010", *compare)]
    if (a[0] <= b[0] if maximum else a[0] >= b[0]):
        path.append(("IL_001B", "060003EF", "op_Equality"))
    if a[0] == b[0]:
        path.append(("IL_0023", "0600042C", "IsNegative"))
    for child, (site, token, name) in zip(children, path, strict=True):
        nested = frame_at(child, (entry, CORE, parent, site, token, CORE, token, "System.Decimal::" + name))
        if name == "Abs":
            ctor, = nested
            require(not frame_at(ctor, (entry, CORE, token, "IL_000E", "06000398", CORE, "06000398",
                                        "System.Decimal::.ctor")), "unexpected constructor dependency")
        elif name == "IsNegative":
            require(not nested, "extra sign child")
        else:
            cmp, = nested
            frame_at(cmp, (entry, CORE, token, "IL_0004", "06000473", CORE, "06000473",
                           "System.Decimal+DecCalc::VarDecCmp"))
            node = proof.comparison(0, a, b, Counter()).children[0]
            proof.inspect_node(meta, cmp, node, entry, f"{op}/{index}", Counter(), root=True)


def verify(args):
    fx, out, hosts = args.runtime.resolve(), args.out.resolve(), args.hosts.resolve()
    require(not out.is_relative_to(fx) and all(digest(fx / f) == h for f, h in IMAGES.items()), "runtime")
    out.mkdir(parents=True)
    proof.imports(ROOT)
    facade, core = [fx / name for name in IMAGES]
    caller, bridge, cases = prepare(out)
    meta = metadata(out, caller, core)
    image, *lines = (out / "sites.tsv").read_text(encoding="utf8").splitlines()
    sites = {name: row for name, *row in (line.split("\t") for line in lines)}
    records = proof.rows(out / "oracle.tsv")
    require(digest(Path(image)) == CORE and len(lines) == len(sites) == 18 and
            [r[1] for r in records if len(r) == 7 and r[0] == "Entry"] == list(cases) and
            len(records) == len(cases) == 16, "oracle")
    for name, op in cases.items():
        expected = [OPS[op][0], "System.Decimal::" + op]
        require(sites[op][3:] == expected, "wrong bridge target")
        if name.startswith("Foreign"):
            expected = [sites[op][0], "Bridge::" + op]
        require(sites[name][3:] == expected, "wrong caller target")
    rows = {name: list(map(int, values)) for _, name, *values in records}
    direct = {k: v for k, v in rows.items() if k.startswith("Direct")}
    foreign = {k: v for k, v in rows.items() if k.startswith("Foreign")}
    jobs = [("direct", hosts, [facade, core], direct, "managed"),
            ("foreign", hosts, [bridge, facade, core], foreign, "managed"),
            ("missing-core", hosts, [facade], direct, "reject"),
            ("missing-bridge", hosts, [facade, core], foreign, "reject"),
            ("restored", hosts, [core, facade, bridge], foreign, "managed")]
    if args.before:
        before = args.before.resolve()
        jobs[:0] = [("old-direct", before, [facade, core], direct, "legacy"),
                    ("old-foreign", before, [bridge, facade, core], foreign, "reject")]
    files = {Path(__file__), caller, bridge, facade, core, out / "sites.tsv", out / "oracle.tsv"}
    for _, folder, _, _, _ in jobs:
        files.update(folder / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    hashes = {f: digest(f) for f in sorted(files)}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    for label, folder, images, selected, route in jobs:
        actual, dispatch, managed = invoke(folder, out, label, images, caller, selected)
        events = proof.rows(managed)
        roots = iter(proof.parse_events(events))
        for name, expected in selected.items():
            require([actual[name, x] for x in INPUTS] == answers(name, expected, route), label + "/" + name)
            if route == "reject":
                continue
            entry, op = "Entry::" + name, cases[name]
            token, offset, raw, target, owner = sites[name]
            old = [entry, offset, "100C7", OPS[op][1], entry, token]
            linked = [owner, offset, "20000", target, entry, token]
            call = [entry, offset, "28", raw, entry, token]
            require([r for r in dispatch if r[1] == offset and r[4:] == [entry, token]] ==
                    [call, old if route == "legacy" else linked] * len(INPUTS), "wrong dispatch")
            if route == "managed":
                for i in range(len(INPUTS)):
                    root, site, source = next(roots), sites[name], hashes[caller]
                    if name.startswith("Foreign"):
                        root, = frame_at(root, (entry, source, *site[:3], hashes[bridge], *site[3:]))
                        site, source = sites[op], hashes[bridge]
                    inspect(frame_at(root, (entry, source, *site[:3], CORE, *site[3:])), entry, op, i, meta)
        require(next(roots, None) is None, "extra root")
        require(route != "reject" or not dispatch, "unexpected execution")
        require(route != "managed" or not any(r[2] == "100C7" and r[3] in ("00000032", "00000033")
                                              for r in dispatch), "retired native")
        print("PASS", label, route, 5 * len(selected), "rows per host", len(events), "events", flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    verify(parser.parse_args())
