"""Compare the signed and unsigned generic Decimal conversions with .NET 10.0.14."""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, answers, digest, invoke
from decimal_integer_implicit import KINDS as DIRECT
from external_cases import build
from migration import require


KINDS = {**DIRECT, "IntPtr": ("nint", "x"), "UIntPtr": ("nuint", "x")}
MODES = ("CreateChecked", "CreateSaturating", "CreateTruncating")
ORACLE = r"""
}

internal static class Inspector
{
    const BindingFlags All = BindingFlags.Public | BindingFlags.NonPublic |
                              BindingFlags.Static | BindingFlags.Instance;
    static HashSet<int> bodies = new();
    static HashSet<(Type, int)> methods = new();

    static void Body(MethodBase method)
    {
        if (!bodies.Add(method.MetadataToken)) return;
        var data = method.GetMethodBody().GetILAsByteArray();
        Console.Error.WriteLine($"B\t{method.MetadataToken:X8}\t{method.DeclaringType.FullName}::{method.Name}" +
                                $"\t{Convert.ToHexString(data)}");
    }

    static void Generic(Type source, MethodInfo method)
    {
        if (!methods.Add((source, method.MetadataToken))) return;
        Body(method);
        var data = method.GetMethodBody().GetILAsByteArray();
        for (int i = 0; i + 4 < data.Length; i++)
        {
            if (data[i] != 0x28 || data[i+4] != 0x2b) continue;
            int token = BitConverter.ToInt32(data, i + 1);
            var target = (MethodInfo)method.Module.ResolveMethod(token, null, method.GetGenericArguments());
            if (!target.Name.Contains("TryConvert")) continue;
            if (target.DeclaringType.IsInterface)
            {
                var map = source.GetInterfaceMap(target.DeclaringType);
                var index = Array.FindIndex(map.InterfaceMethods, m => m.MetadataToken == target.MetadataToken);
                target = map.TargetMethods[index].MakeGenericMethod(target.GetGenericArguments());
            }
            Console.Error.WriteLine($"M\t{source.Name}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}" +
                                    $"\t{target.MetadataToken:X8}");
            Generic(source, target);
        }
    }

    static void Row(string name, Converter<int,int> test, string method, Type source)
    {
        var m = test.Method;
        var il = m.GetMethodBody().GetILAsByteArray();
        int count = 0;
        for (int i = 0; i + 9 < il.Length; i++)
        {
            if (il[i] != 0x28 || il[i + 4] != 0x2b || il[i + 5] != 0x28) continue;
            int member = BitConverter.ToInt32(il, i + 1);
            var entry = m.Module.ResolveMethod(member) as System.Reflection.MethodInfo;
            if (entry == null || entry.DeclaringType != typeof(decimal) || entry.Name != method) continue;
            var args = entry.GetParameters();
            if (!entry.IsStatic || entry.ReturnType != typeof(decimal) || args.Length != 1 ||
                args[0].ParameterType != source || entry.GetGenericArguments()[0] != source)
                throw new Exception(name + " wrong closure");
            int bits = BitConverter.ToInt32(il, i + 6);
            var getBits = m.Module.ResolveMethod(bits);
            if (getBits.DeclaringType != typeof(decimal) || getBits.Name != "GetBits")
                throw new Exception(name + " wrong observer");
            Generic(source, entry);
            Console.Error.WriteLine($"{name}\t{m.MetadataToken:X8}\tIL_{i:X4}\t{member:X8}\t" +
                                    $"{entry.MetadataToken:X8}\tSystem.Decimal::{method}\t{bits:X8}");
            ++count;
        }
        if (count != 1) throw new Exception(name);
        Console.Write(name);
        foreach (var x in new int[] {0, 1, -1, int.MinValue, int.MaxValue}) Console.Write("\t" + test(x));
        Console.WriteLine();
    }
    public static void Main()
    {
        Console.WriteLine(typeof(decimal).Assembly.Location);
        Body(typeof(Type).GetMethod("GetTypeFromHandle", All));
        Body(typeof(Type).GetMethod("op_Equality", All));
        foreach (var op in typeof(decimal).GetMethods(All))
            if (op.Name == "op_Implicit" && op.GetParameters()[0].ParameterType.IsPrimitive) Body(op);
        foreach (var ctor in typeof(decimal).GetConstructors(All))
            if (ctor.GetParameters().Length == 1 && ctor.GetParameters()[0].ParameterType.IsPrimitive) Body(ctor);
"""


def prepare(out):
    code = ["using System;", "using System.Reflection;", "using System.Collections.Generic;",
            "public static class Entry {"]
    checks, cases = [], {}
    for kind, (alias, expr) in KINDS.items():
        for mode in MODES:
            for word in range(4):
                name = f"{mode}{kind}Word{word}"
                cast = f"decimal.{mode}<{alias}>(unchecked(({alias})({expr})))"
                code.append(f"public static int {name}(int x) => decimal.GetBits({cast})[{word}];")
                checks.append(f'Row("{name}", Entry.{name}, "{mode}", typeof({alias}));')
                cases[name] = mode, kind
    app = build(out / "caller", "DecimalCreate", "\n".join([*code, ORACLE, *checks, "}", "}"]),
                "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", app], capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    proc.check_returncode()
    return app, cases


def inspect(out, cases):
    path, *inputs = (out / "oracle.tsv").read_text().splitlines()
    require(digest(Path(path)) == CORE, "reference CoreLib mismatch")
    rows = {line.split()[0]: list(map(int, line.split()[1:])) for line in inputs}
    require(list(rows) == list(cases) and len(inputs) == len(cases) and
            all(len(values) == len(INPUTS) for values in rows.values()), "invalid reference rows")
    bodies, specs, sites = {}, {}, {}
    for line in (out / "sites.tsv").read_text().splitlines():
        kind, *data = line.split("\t")
        if kind == "B":
            token, name, il = data
            require(token not in bodies, "duplicate physical method")
            bodies[token] = name, bytes.fromhex(il)
        elif kind == "M":
            name, parent, il, member, target = data
            key = name, parent, il, member
            require(key not in specs, "duplicate instantiation")
            specs[key] = target
        else:
            require(kind not in sites and len(data) == 6, "duplicate or incomplete site")
            sites[kind] = data
    require(sites.keys() == cases.keys() and len({site[2] for site in sites.values()}) == 33,
            "wrong entry MethodSpec coverage")
    require(len(specs) == 66 and all(k in bodies for k in specs.values()), "wrong closed helper inventory")
    return rows, sites, bodies, specs


def frames(name, case, site, history, client, core, bodies, specs, hits):
    mode, kind = case
    kind = kind.removeprefix("High")
    token, il, operand, target, owner, _ = site
    root = ["Entry::" + name, client, token, il, operand, core, target, owner]
    require(owner == "System.Decimal::" + mode, "wrong entry target")
    stack, calls = [], []
    while True:
        row = next(history)
        fields, event = row[:-1], row[-1]
        if event == "return":
            require(stack and stack.pop() == fields, name + " mismatched return")
            if not stack:
                break
            continue
        require(event == "enter" and len(fields) == 8, name + " unexpected event")
        entry, image, parent, offset, member, destination, child, method = fields
        require(entry == root[0] and destination == core and bodies[child][0] == method,
                name + " wrong target identity")
        if not stack:
            require(fields == root, name + " wrong caller")
        else:
            require(image == core and stack[-1][6] == parent, name + " wrong parent")
            data = bodies[parent][1]
            pos = int(offset[3:], 16)
            opcode = 0x73 if method == "System.Decimal::.ctor" else 0x28
            require(offset == f"IL_{pos:04X}", name + " inconsistent IL offset")
            if data[pos:pos + 2] == b"\xfe\x16":
                # The trace points at constrained., while reflection gives the
                # physical call offset immediately following its TypeSpec.
                require(data[pos + 5] == 0x1b and member.startswith("2B"), name + " wrong constrained target")
                pos += 6
            expected = specs[kind, parent, f"IL_{pos:04X}", member] if member.startswith("2B") else member
            require(pos + 5 <= len(data) and data[pos] == opcode and
                    int(member, 16) == int.from_bytes(data[pos+1:pos+5], "little") and child == expected,
                    name + " wrong physical operand or closed target")
        stack.append(fields)
        calls.append(method)
        hits[method] += 1
    conversion = "System.Decimal::TryConvertFrom" + ("Checked" if mode == "CreateChecked" else "")
    signed = kind in ("SByte", "Int16", "Int32", "Int64", "IntPtr")
    require(calls.count(conversion) == 1 and sum("TryConvertTo" in m for m in calls) == int(signed) and
            calls.count("System.Decimal::op_Implicit") == calls.count("System.Decimal::.ctor") == 1 and
            calls[-2:] == ["System.Decimal::op_Implicit", "System.Decimal::.ctor"] and
            calls.count("System.Type::GetTypeFromHandle") == 2 * calls.count("System.Type::op_Equality") > 0,
            name + " wrong conversion path")


def check(hosts, out, label, images, app, rows, cases, sites, bodies, specs, route, core=CORE):
    actual, trace, path = invoke(hosts, out, label, images, app, rows)
    history = iter(row.split("\t") for row in path.read_text().splitlines())
    expected, hits = [], Counter()
    client = digest(app)
    for name, values in rows.items():
        mode, kind = cases[name]
        token, il, operand, child, method, bits = sites[name]
        legacy = route == "legacy" and kind not in ("IntPtr", "UIntPtr")
        rejected = route in ("reject", "invalid") or (route == "legacy" and not legacy)
        wanted = answers(name, values, "reject") if rejected else [(v, 0) for v in values]
        if route == "invalid":
            wanted = [(sentinel, 3) for sentinel, _ in wanted]
        require([actual[name, x] for x in INPUTS] == wanted, f"{label}/{name} wrong values or status")
        if rejected:
            continue
        entry = "Entry::" + name
        offset = f"IL_{int(il[3:], 16) + 5:04X}"
        for _ in INPUTS:
            expected.append([entry, il, "28", operand, entry, token])
            if legacy:
                normalized = kind.removeprefix("High")
                id_ = (2 if normalized == "Int64" else 3 if normalized == "UInt64" else
                       1 if normalized in ("Byte", "UInt16", "UInt32", "Char") else 0)
                expected.append([entry, il, "100C7", f"{id_:08X}", entry, token])
            else:
                expected.append([method, il, "20000", child, entry, token])
                frames(name, (mode, kind), sites[name], history, client, core, bodies, specs, hits)
            expected.append([entry, offset, "28", bits, entry, token])
            expected.append([entry, offset, "100C7", "00000009", entry, token])
    require(next(history, None) is None and trace == expected, label + " dispatch or trailing frame mismatch")
    print(f"{label} {route} methods={len(rows)} rows={len(rows)*5} enters={sum(hits.values())} "
          f"operators={hits['System.Decimal::op_Implicit']}", flush=True)


def mutations(hosts, out, fx, app, rows, cases, sites, bodies, specs):
    original = fx[1].read_bytes()
    folder = out / "mutations"
    folder.mkdir()
    copy = folder / fx[1].name
    edits = ["case\tsha256\tbody\told\tnew"]

    def probe(label, token, replacement, selected, route):
        name, il = bodies[token]
        require(original.count(il) == 1 and len(il) == len(replacement) and il != replacement, label + " edit")
        copy.write_bytes(original.replace(il, replacement, 1))
        changed = digest(copy)
        metadata = {**bodies, token: (name, replacement)}
        edits.append(f"{label}\t{changed}\t{token}\t{il.hex()}\t{replacement.hex()}")
        check(hosts, folder, label, [fx[0], copy], app, selected, cases, sites, metadata, specs, route, changed)

    # An alternate physical high-word assignment must survive the generic
    # helper's box/unbox pair, out slot and return. No .NET code runs from the copy.
    ctors = [(t, il) for t, (m, il) in bodies.items() if m == "System.Decimal::.ctor" and
             b"\x65\x10\x01\x02\x03\x6e\x7d" in il]
    require(len(ctors) == 1 and ctors[0][1][-7:-5] == b"\x16\x7d", "wrong Int32 constructor")
    token, il = ctors[0]
    signed = {key: value for key, value in rows.items() if cases[key][1] == "Int32"}
    changed = {key: [1] * 5 if key.endswith("Word2") else value for key, value in signed.items()}
    probe("high-word", token, il[:-7] + b"\x17" + il[-6:], changed, "linked")
    probe("receiver", token, il.replace(b"\x10\x01", b"\x10\x00"), signed, "reject")

    # Switch only the destination of the first stobj from Decimal to Byte.
    # The closed output reference must retain its original TypeDef identity.
    byte = {key: value for key, value in rows.items() if cases[key] == ("CreateChecked", "Byte")}
    root = sites[next(iter(byte))][3]
    origin = bodies[root][1]
    method = next(child for (kind, caller, _, _), child in specs.items() if
                  kind == "Byte" and caller == root and bodies[child][0] == "System.Decimal::TryConvertFromChecked")
    helper = bodies[method][1]
    require(origin[10] == helper[10] == 0xd0 and origin[14] == helper[14] == 2, "wrong ldtoken shapes")
    expected, other = origin[11:15], helper[11:15]
    probe("wrong-output", method, helper.replace(b"\x81" + expected, b"\x81" + other, 1), byte, "invalid")
    (folder / "changes.tsv").write_text("\n".join(edits) + "\n", encoding="ascii")
    require(digest(fx[1]) == CORE, "original CoreLib changed")


def verify(hosts, runtime, out, before, retained):
    fx = [runtime / name for name in IMAGES]
    for path in fx:
        require(digest(path) == IMAGES[path.name], "wrong runtime image " + path.name)
    out.mkdir(parents=True)
    app, cases = prepare(out)
    rows, sites, bodies, specs = inspect(out, cases)
    files = [*fx, app, Path(__file__), out / "oracle.tsv", out / "sites.tsv"]
    jobs = []
    if before:
        jobs.append((before, "baseline", fx, "legacy"))
    jobs.extend([(hosts, "normal", fx, "linked"), (hosts, "reverse", list(reversed(fx)), "linked"),
                 (hosts, "absent", [], "legacy" if retained else "reject")])
    if not retained:
        jobs.extend([(hosts, "no-core", fx[:1], "reject"), (hosts, "no-facade", fx[1:], "reject")])
    for pair in ([hosts, before] if before else [hosts]):
        files.extend([pair / "priority_plain.exe", pair / "bcl_audit_host.exe"])
    hashes = {p: digest(p) for p in files}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    for pair, label, images, route in jobs:
        check(pair, out, label, images, app, rows, cases, sites, bodies, specs, route)
    mutations(hosts, out, fx, app, rows, cases, sites, bodies, specs)
    budget = hosts / "decimal_create_budget.exe"
    if budget.exists():
        p = subprocess.run([budget, app, *fx], timeout=120, capture_output=True)
        (out / "budget.log").write_bytes(p.stdout + p.stderr)
        p.check_returncode()
    require(all(digest(path) == h for path, h in hashes.items()), "input changed during run")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    parser.add_argument("--retained", action="store_true", help="intermediate build retains native integers")
    verify(**vars(parser.parse_args()))
