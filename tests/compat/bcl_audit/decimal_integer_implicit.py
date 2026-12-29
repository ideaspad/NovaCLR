"""Validate integer-to-Decimal operators through direct and forwarded CoreLib IL.

Run with --hosts HOSTS --runtime FX --out NEW [--before BASELINE].
Uses the two existing priority hosts, a generated caller and an independent .NET oracle.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import reference


# A second Int64/UInt64 shape places every one of the five inputs in the high word.
# It exercises the signed minimum and the unsigned top bit without folded constants.
KINDS = {
    "Char": ("char", "x"), "SByte": ("sbyte", "x"), "Byte": ("byte", "x"),
    "Int16": ("short", "x"), "UInt16": ("ushort", "x"),
    "Int32": ("int", "x"), "UInt32": ("uint", "x"),
    "Int64": ("long", "x"), "UInt64": ("ulong", "x"),
    "HighInt64": ("long", "(long)x << 32"), "HighUInt64": ("ulong", "(long)x << 32"),
}
ORACLE = r"""
    static void Site(Type source, string method, Type owner, string name, Type arg)
    {
        var m = source.GetMethod(method);
        var il = m.GetMethodBody().GetILAsByteArray();
        int seen = 0;
        for (int i = 0; i + 4 < il.Length; ++i)
        {
            if (il[i] != 0x28 || il[i + 4] != 0x0a) continue;
            int token = BitConverter.ToInt32(il, i + 1);
            var callee = m.Module.ResolveMethod(token) as System.Reflection.MethodInfo;
            if (callee == null || callee.DeclaringType != owner || callee.Name != name) continue;
            var args = callee.GetParameters();
            if (!callee.IsStatic || callee.ReturnType != typeof(decimal) ||
                args.Length != 1 || args[0].ParameterType != arg)
                throw new Exception(method + " -> " + callee);
            string constructor = "", operatorIL = "", constructorIL = "", bits = "";
            if (source == typeof(Entry)) {
                if (i + 9 >= il.Length || il[i + 5] != 0x28) throw new Exception("missing GetBits");
                int operand = BitConverter.ToInt32(il, i + 6);
                var getBits = m.Module.ResolveMethod(operand) as System.Reflection.MethodInfo;
                if (getBits == null || getBits.DeclaringType != typeof(decimal) || getBits.Name != "GetBits" ||
                    getBits.ReturnType != typeof(int[]) || getBits.GetParameters().Length != 1 ||
                    getBits.GetParameters()[0].ParameterType != typeof(decimal))
                    throw new Exception("wrong GetBits operand");
                bits = operand.ToString("X8");
            }
            if (owner == typeof(decimal)) {
                var body = callee.GetMethodBody().GetILAsByteArray();
                if (body.Length != 7 || body[0] != 2 || body[1] != 0x73 || body[6] != 0x2a)
                    throw new Exception("unexpected operator IL");
                var ctor = callee.Module.ResolveMethod(BitConverter.ToInt32(body, 2));
                if (!ctor.IsConstructor || ctor.DeclaringType != owner || ctor.GetParameters().Length != 1)
                    throw new Exception("unexpected newobj target");
                constructor = ctor.MetadataToken.ToString("X8");
                operatorIL = Convert.ToHexString(body);
                constructorIL = Convert.ToHexString(ctor.GetMethodBody().GetILAsByteArray());
            }
            Console.Error.WriteLine($"{method}\t{m.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                                    $"{callee.MetadataToken:X8}\t{owner.FullName}::{name}\t{constructor}\t" +
                                    $"{operatorIL}\t{constructorIL}\t{bits}");
            ++seen;
        }
        if (seen != 1) throw new Exception(method);
    }

    static void Row(string name, Converter<int,int> test, Type owner, string op, Type arg)
    {
        Site(typeof(Entry), name, owner, op, arg);
        Console.Write(name);
        foreach (int x in new int[] {0, 1, -1, int.MinValue, int.MaxValue})
            Console.Write("\t" + test(x));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(typeof(decimal).Assembly.Location);
"""


def prepare(out):
    bridge = ["public static class Bridge {"]
    caller = ["using System;", "public static class Entry {"]
    checks, cases = [], {}
    for kind, (alias, source) in KINDS.items():
        cast = f"(decimal)unchecked(({alias})({source}))"
        bridge.append(f"public static decimal {kind}(int x) => {cast};")
        checks.append(f'Site(typeof(Bridge), "{kind}", typeof(decimal), "op_Implicit", typeof({alias}));')
        for route, expr, owner, op, arg in (
                ("Direct", cast, "decimal", "op_Implicit", alias),
                ("Foreign", f"Bridge.{kind}(x)", "Bridge", kind, "int")):
            for word in range(4):
                name = f"{route}{kind}Word{word}"
                cases[name] = (kind, route == "Foreign")
                caller.append(f"public static int {name}(int x) => decimal.GetBits({expr})[{word}];")
                checks.append(f'Row("{name}", {name}, typeof({owner}), "{op}", typeof({arg}));')
    library = build(out / "bridge", "IntegerBridge", "\n".join([*bridge, "}"]), PROJECT)
    app = build(out / "caller", "IntegerClient", "\n".join([*caller, ORACLE, *checks, "}", "}"]),
                "<OutputType>Exe</OutputType>" + PROJECT + reference("IntegerBridge", "bridge"))
    require(digest(app.with_name(library.name)) == digest(library), "bridge copy changed")
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", app], capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    proc.check_returncode()
    return app, library, cases


def inspect(out, cases):
    path, *inputs = (out / "oracle.tsv").read_text().splitlines()
    require(digest(Path(path)) == CORE, "oracle loaded a different CoreLib")
    values = {row.split()[0]: list(map(int, row.split()[1:])) for row in inputs}
    require(list(values) == list(cases) and len(inputs) == len(cases) and
            all(len(row) == len(INPUTS) for row in values.values()), "wrong oracle rows")
    records = [row.split("\t") for row in (out / "sites.tsv").read_text().splitlines()]
    sites = {name: data for name, *data in records}
    require(len(sites) == len(records) and sites.keys() == cases.keys() | KINDS.keys() and
            all(len(site) == 9 for site in sites.values()), "unexpected call inventory")
    targets = {sites[kind][3] for kind in KINDS}
    ctors = {sites[kind][5] for kind in KINDS}
    require(len(targets) == 9 and len(ctors) == 4, "operator or constructor coverage changed")
    for name, (kind, foreign) in cases.items():
        item = sites[name]
        require((item[3] == sites[kind][0] if foreign else item[3:8] == sites[kind][3:8]) and item[8],
                "caller/bridge target mismatch " + name)
    return values, sites


def expected(name, kind, foreign, sites, client, library, core, route):
    entry = "Entry::" + name
    token, il, operand, callee, target, constructor, _, _, bits = sites[name]
    trace = [[entry, il, "28", operand, entry, token]]
    events = []
    if route == "legacy":
        # Derive the old native route from the .NET operator's actual newobj operand.
        op = {sites[k][5]: i for i, k in enumerate(("Int32", "UInt32", "Int64", "UInt64"))}
        trace.append([entry, il, "100C7", f"{op[constructor]:08X}", entry, token])
    else:
        trace.append([target, il, "20000", callee, entry, token])
        path = [[entry, client, token, il, operand, library if foreign else core, callee, target]]
        if foreign:
            caller, site, member, callee, target, constructor, *_ = sites[kind]
            path.append([entry, library, caller, site, member, core, callee, target])
        path.append([entry, core, callee, "IL_0001", constructor, core, constructor, "System.Decimal::.ctor"])
        events = [frame + ["enter"] for frame in path] + [frame + ["return"] for frame in reversed(path)]
    offset = f"IL_{int(il[3:], 16) + 5:04X}"
    # GetBits is only an observer. Keep its native operation visible and separate.
    trace.extend([[entry, offset, "28", bits, entry, token], [entry, offset, "100C7", "00000009", entry, token]])
    return trace, events


def check(hosts, out, label, images, app, bridge, rows, cases, sites, route, core=CORE):
    observed, dispatch, managed = invoke(hosts, out, label, images, app, rows)
    events = [row.split("\t") for row in managed.read_text().splitlines()]
    trace, history = [], []
    client, library = digest(app), digest(bridge)
    for name, wanted in rows.items():
        actual = [observed[name, x] for x in INPUTS]
        if route in ("reject", "invalid"):
            refused = [(sentinel, 3 if route == "invalid" else status)
                       for sentinel, status in answers(name, wanted, "reject")]
            require(actual == refused, f"{label}/{name} unexpected refusal {actual}")
            continue
        require(actual == [(value, 0) for value in wanted], f"{label}/{name} wrong output {actual}")
        calls, frames = expected(name, *cases[name], sites, client, library, core, route)
        trace.extend(calls * len(INPUTS))
        history.extend(frames * len(INPUTS))
    require(trace == dispatch and history == events, label + " incorrect physical dispatch or frame order")
    print(f"{label} {route} methods={len(rows)} rows={len(rows)*5} events={len(events)}", flush=True)


def mutate(hosts, out, fx, app, bridge, rows, cases, sites):
    # Edit only a private copy. The independent oracle supplied complete, unique
    # IL bodies in the locked image, so the edits need no private image offsets.
    original = fx[1].read_bytes()
    folder = out / "mutations"
    folder.mkdir()
    copy = folder / fx[1].name
    changes = ["case\tsha256\tbody\toriginal\tchanged"]
    images = [fx[0], copy, bridge]
    direct = {k: v for k, v in rows.items() if cases[k][0] == "Int32"}
    wide = {k: v for k, v in rows.items() if cases[k][0] == "Int64"}
    ctor = bytes.fromhex(sites["Int32"][7])
    signed = bytes.fromhex(sites["Int64"][6])
    unsigned = bytes.fromhex(sites["UInt64"][6])
    narrow = bytes.fromhex(sites["Int32"][6])
    require(original.count(ctor) == original.count(signed) == 1 and len(signed) == len(unsigned) == len(narrow)
            and ctor.count(b"\x10\x01") == 1 and ctor[-7:-5] == b"\x16\x7d"
            and ctor[-14:-12] == b"\x6e\x7d" and ctor[-1] == 0x2a, "unexpected constructor body")

    def run(name, body, change, selected, route, records=sites):
        require(len(body) == len(change) and change != body, "wrong mutation " + name)
        copy.write_bytes(original.replace(body, change, 1))
        changed = digest(copy)
        changes.append(f"{name}\t{changed}\t{original.index(body)}\t{body.hex()}\t{change.hex()}")
        check(hosts, folder, name, images, app, bridge, selected, cases, records, route, changed)

    # Rebind newobj to an otherwise valid constructor with the same stack width.
    # Its output must follow the UInt64 oracle and the trace must identify its token.
    rebound = {k: v.copy() for k, v in sites.items()}
    for key in (*wide, "Int64"):
        if rebound[key][5]:
            rebound[key][5] = sites["UInt64"][5]
    switched = {k: rows[k.replace("Int64", "UInt64")] for k in wide}
    run("unsigned", signed, unsigned, switched, "linked", rebound)
    # Write a nonzero high word. This independent control observes the actual stfld value.
    changed_high = {k: [1] * len(v) if k.endswith("Word2") else v for k, v in direct.items()}
    run("high", ctor, ctor[:-7] + b"\x17" + ctor[-6:], changed_high, "linked")
    run("wrong-width", signed, narrow, wide, "invalid")
    run("receiver", ctor, ctor.replace(b"\x10\x01", b"\x10\x00"), direct, "reject")
    run("hidden-slot", ctor, ctor.replace(b"\x10\x01", b"\x10\x02"), direct, "invalid")
    # Low64 now targets the UInt32 field. Omitting High32 separately leaves an
    # incomplete receiver even though another Int32 field is type-compatible.
    run("field-width", ctor, ctor[:-12] + ctor[-5:-1] + ctor[-8:], direct, "invalid")
    flags = ctor.index(b"\x7d") + 1
    run("missing-high", ctor, ctor[:-5] + ctor[flags:flags + 4] + ctor[-1:], direct, "invalid")
    (folder / "changes.tsv").write_text("\n".join(changes) + "\n", encoding="ascii")
    require(digest(fx[1]) == CORE, "original CoreLib changed")


def verify(hosts, runtime, out, before, retained):
    fx = [runtime / name for name in IMAGES]
    for path in fx:
        require(digest(path) == IMAGES[path.name], "runtime image mismatch " + path.name)
    out.mkdir(parents=True)
    app, bridge, cases = prepare(out)
    values, sites = inspect(out, cases)
    direct = {k: v for k, v in values.items() if not cases[k][1]}
    foreign = {k: v for k, v in values.items() if cases[k][1]}
    files = [*fx, app, bridge, out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    for pair in ([hosts, before] if before else [hosts]):
        files.extend([pair / "priority_plain.exe", pair / "bcl_audit_host.exe"])
    hashes = {path: digest(path) for path in files}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    jobs = []
    if before:
        jobs.extend([(before, "before", fx, direct, "legacy"),
                     (before, "before-foreign", [bridge, *fx], foreign, "reject")])
    jobs.extend([(hosts, "direct", fx, direct, "linked"),
                 (hosts, "foreign", [bridge, *fx], foreign, "linked"),
                 (hosts, "reverse", [*reversed(fx), bridge], values, "linked"),
                 (hosts, "absent", [], direct, "legacy" if retained else "reject"),
                 (hosts, "no-bridge", fx, foreign, "reject"),
                 (hosts, "bridge-only", [bridge], foreign, "reject")])
    if not retained:
        jobs.extend([(hosts, "no-core", fx[:1], direct, "reject"),
                     (hosts, "no-facade", fx[1:], direct, "reject")])
    for pair, label, images, rows, route in jobs:
        check(pair, out, label, images, app, bridge, rows, cases, sites, route)
    mutate(hosts, out, fx, app, bridge, values, cases, sites)
    require(all(digest(path) == h for path, h in hashes.items()), "test inputs changed during replay")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    parser.add_argument("--retained", action="store_true", help="intermediate build still has native fallback")
    verify(**vars(parser.parse_args()))
