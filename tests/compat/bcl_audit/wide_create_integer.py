"""Inspect signed CoreLib IL and replay integral Int128 / UInt128 Create* calls on both NovaCLR hosts."""
import argparse
from collections import Counter
from pathlib import Path
import re
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, answers, digest, invoke
from decimal_create_integer import KINDS, MODES
from external_cases import build
from migration import require

INSPECT = r"""
}
internal static class Inspector
{
    const BindingFlags All = BindingFlags.Public | BindingFlags.NonPublic |
                             BindingFlags.Static | BindingFlags.Instance;
    static HashSet<int> bodies = new();
    static HashSet<(Type, int, Type)> methods = new();

    static void Body(MethodBase method)
    {
        if (!bodies.Add(method.MetadataToken)) return;
        var data = method.GetMethodBody().GetILAsByteArray();
        Console.Error.WriteLine($"B\t{method.MetadataToken:X8}\t{method.DeclaringType.FullName}::{method.Name}" +
                                $"\t{Convert.ToHexString(data)}");
    }

    static void Generic(Type source, Type destination, MethodInfo method)
    {
        if (!methods.Add((source, method.MetadataToken, destination))) return;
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
            Console.Error.WriteLine($"M\t{source.Name}\t{destination.Name}\t{method.MetadataToken:X8}" +
                                    $"\tIL_{i:X4}\t{token:X8}\t{target.MetadataToken:X8}");
            Generic(source, destination, target);
        }
    }

    static void Row(string name, Converter<int,int> test, string method, Type source, Type dest)
    {
        var il = test.Method.GetMethodBody().GetILAsByteArray();
        int count = 0;
        for (int i = 0; i+4 < il.Length; ++i)
        {
            if (il[i] != 0x28 || il[i+4] != 0x2b) continue;
            int token = BitConverter.ToInt32(il, i+1);
            var entry = (MethodInfo)test.Method.Module.ResolveMethod(token);
            if (entry.DeclaringType != dest || entry.Name != method ||
                entry.GetGenericArguments()[0] != source) throw new Exception(name);
            Generic(source, dest, entry);
            Console.Error.WriteLine($"R\t{name}\t{test.Method.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}" +
                                    $"\t{entry.MetadataToken:X8}\t{dest.FullName}::{method}\t{source.Name}");
            ++count;
        }
        if (count != 1) throw new Exception(name);
        Console.Write(name);
        foreach (var x in new int[] {0, 1, -1, int.MinValue, int.MaxValue}) Console.Write("\t" + test(x));
        Console.WriteLine();
    }
    public static void Main()
    {
        Console.WriteLine(typeof(Int128).Assembly.Location);
        Body(typeof(Type).GetMethod("GetTypeFromHandle", All));
        Body(typeof(Type).GetMethod("op_Equality", All));
        Body(typeof(int).Assembly.GetType("System.ThrowHelper").GetMethod("ThrowOverflowException", All,
                                                                        null, Type.EmptyTypes, null));
        Body(typeof(OverflowException).GetConstructor(Type.EmptyTypes));
        foreach (var type in new[] {typeof(Int128), typeof(UInt128)})
        {
            Body(type.GetConstructor(new[]{typeof(ulong), typeof(ulong)}));
            foreach (var op in type.GetMethods(All))
                if (op.Name == "get_MinValue" || (op.Name is "op_Implicit" or "op_Explicit" or
                    "op_CheckedExplicit") && op.ReturnType == type &&
                    op.GetParameters()[0].ParameterType.IsPrimitive) Body(op);
        }
"""


def generate():
    code = ["using System;", "using System.Reflection;", "using System.Collections.Generic;",
            "public static class Entry {"]
    checks, cases = [], {}
    for owner in ("Int128", "UInt128"):
        for kind, (alias, expr) in KINDS.items():
            for mode in MODES:
                for word in range(4):
                    name = f"{owner}{mode}{kind}Word{word}"
                    cast = f"{owner}.{mode}<{alias}>(unchecked(({alias})({expr})))"
                    result = f"unchecked((int)({cast} >> {word * 32}))" if word else f"unchecked((int){cast})"
                    body = f"return {result};"
                    if owner == "UInt128" and mode == "CreateChecked":
                        body = "try { " + body + " } catch (OverflowException) { return -90817; }"
                    code.append(f"public static int {name}(int x) {{ {body} }}")
                    checks.append(f'Row("{name}", Entry.{name}, "{mode}", typeof({alias}), typeof({owner}));')
                    cases[name] = owner, kind, mode
    return "\n".join([*code, INSPECT, *checks, "}", "}"]), cases


def prepare(out):
    code, cases = generate()
    caller = build(out / "caller", "WideCreate", code, "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller], capture_output=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    proc.check_returncode()
    return caller, cases


def inspect(out, cases):
    path, *inputs = (out / "oracle.tsv").read_text().splitlines()
    require(digest(Path(path)) == CORE, "reference CoreLib mismatch")
    rows = {line.split()[0]: list(map(int, line.split()[1:])) for line in inputs}
    require(list(rows) == list(cases) and len(inputs) == len(cases) == 312 and
            all(len(values) == len(INPUTS) for values in rows.values()), "invalid reference rows")
    bodies, specs, sites = {}, {}, {}
    for line in (out / "sites.tsv").read_text().splitlines():
        kind, *data = line.split("\t")
        if kind == "B":
            token, name, il = data
            require(token not in bodies, "duplicate physical method")
            bodies[token] = name, bytes.fromhex(il)
        elif kind == "M":
            source, destination, parent, il, member, target = data
            key = source, destination, parent, il, member
            require(key not in specs, "duplicate instantiation")
            specs[key] = target
        else:
            name, *site = data
            require(kind == "R" and name not in sites and len(site) == 6, "invalid site")
            owner, source, mode = cases[name]
            require(site[4:] == [f"System.{owner}::{mode}", source.removeprefix("High")], name)
            sites[name] = site
    require(sites.keys() == cases.keys() and len({s[2] for s in sites.values()}) == 66,
            "wrong entry MethodSpec coverage")
    require(len(specs) == 132 and all(k in bodies for k in specs.values()), "wrong closed helper inventory")
    return rows, sites, bodies, specs


def verify_tree(name, owner, site, history, client, library, bodies, specs, fault, hits):
    method, offset, spec, root, target, source = site
    frame = ["Entry::" + name, client, method, offset, spec, library, root, target]
    require(next(history, None) == frame + ["enter"], name + " missing root")
    stack = [frame]
    hits["enter"] += 1
    local = Counter()
    for event in history:
        require(len(event) == 9, name + " bad event")
        entry, parent_hash, parent, location, raw, child_hash, token, child, kind = event
        hits[kind] += 1
        if kind in ("return", "unwind"):
            require(stack.pop() == event[:-1], name + " broken frame")
            local[kind] += 1
            if not stack:
                require(kind == ("unwind" if fault else "return"), name + " wrong exit")
                break
            continue
        require(entry == frame[0] and parent_hash == child_hash == library and parent == stack[-1][6]
                and token in bodies and child == bodies[token][0], name + " wrong body")
        il = bodies[parent][1]
        offset = int(location.removeprefix("IL_"), 16)
        require(location == f"IL_{offset:04X}" and offset < len(il), name + " bad offset")
        if kind == "throw":
            require(fault and il[offset] == 0x7A and token == parent and raw == "00000000" and
                    child == "System.ThrowHelper::ThrowOverflowException", name + " unexpected throw")
            local[kind] += 1
            continue
        if il[offset:offset + 2] == b"\xfe\x16":
            offset += 6
        require(il[offset] in (0x28, 0x73) and len(il) >= offset + 5 and
                raw == il[offset + 1:offset + 5][::-1].hex().upper(), name + " wrong physical operand")
        expected = specs.get((source, owner, parent, f"IL_{offset:04X}", raw)) if raw.startswith("2B") else raw
        require(token == expected, name + " wrong closed method")
        if kind == "service":
            require(fault and il[offset] == 0x73 and child == "System.OverflowException::.ctor",
                    name + " unexpected service")
            local[kind] += 1
        else:
            require(kind == "enter", name + " unknown event")
            require((il[offset] == 0x73) == child.endswith("::.ctor"), name + " wrong construction")
            local[child] += 1
            stack.append(event[:-1])
    require(not stack and local["service"] == local["throw"] == int(fault)
            and local["unwind"] == 4 * int(fault), name + " incomplete exceptional transfer")
    prefix = "System." + owner + "::"
    require(local[prefix + ".ctor"] == int(not fault), name + " missing constructor")
    require(sum(local[prefix + op] for op in ("op_Implicit", "op_Explicit", "op_CheckedExplicit",
                                               "get_MinValue")) == 1, name + " wrong conversion")


def check_capture(observed, trace, managed, names, cases, sites, bodies, specs, client, route, library=CORE):
    def physical_rows():
        with managed.open(encoding="ascii") as stream:
            for line in stream:
                yield line.rstrip().split("\t")

    history = physical_rows()
    hits, visits = Counter(), Counter()
    for name, values in names.items():
        owner, source, mode = cases[name]
        expected = list(zip(values, [0] * len(INPUTS)))
        if route in ("reject", "invalid") or (route == "before" and source.endswith("Ptr")):
            status = 3 if route == "invalid" else 5
            expected = [(sentinel, status) for sentinel, _ in answers(name, values, "reject")]
        require([observed[name, x] for x in INPUTS] == expected, name + " ABI result mismatch")
    require(len(trace) % 2 == 0, "broken dispatch pairs")
    for call, linked in zip(trace[0::2], trace[1::2]):
        entry, offset, kind, raw, caller, method = call
        name = caller.removeprefix("Entry::")
        require(name in names and kind == "28" and entry == caller == "Entry::" + name and
                method == sites[name][0] and linked[1] == offset and linked[4:] == call[4:], name + " dispatch")
        owner, source, mode = cases[name]
        if raw.startswith("0A"):
            require(linked[2] == "100C7" and linked[0] == caller, name + " wrong observer")
            hits["observer"] += 1
            continue
        require([offset, raw] == sites[name][1:3] and visits[name] < len(INPUTS), name + " wrong site")
        fault = owner == "UInt128" and mode == "CreateChecked" and names[name][visits[name]] == -90817
        visits[name] += 1
        if route == "before":
            require(linked[2] == "100E5" and not source.endswith("Ptr"), name + " wrong baseline")
            continue
        require(linked[0] == sites[name][4] and linked[2:4] == ["20001" if fault else "20000", sites[name][3]],
                name + " wrong root binding")
        verify_tree(name, owner, sites[name], history, client, library, bodies, specs, fault, hits)
    require(next(history, None) is None, "trailing events")
    if route in ("invalid", "reject"):
        require(not trace and not hits, "rejected plan executed")
    else:
        require(visits == Counter({k: len(INPUTS) for k in names if route != "before" or
                                   not cases[k][1].endswith("Ptr")}), "missing visits")
    if len(names) == 312 and route == "before":
        require(hits == {"observer": 2240}, "wrong baseline observer count")
    if len(names) == 312 and route == "linked":
        require(hits == {"enter": 55440, "return": 55248, "unwind": 192, "service": 48, "throw": 48,
                         "observer": 2646}, "event coverage drift")
    return visits.total(), hits


def check(hosts, out, label, images, app, rows, cases, sites, bodies, specs, route, library=CORE):
    result = invoke(hosts, out, label, images, app, rows)
    count, hits = check_capture(*result, rows, cases, sites, bodies, specs, digest(app), route, library)
    print("PASS", label, "rows", len(rows) * len(INPUTS), "roots", count, dict(hits), flush=True)


def mutations(hosts, out, images, app, rows, cases, sites, bodies, specs):
    folder = out / "mutations"
    folder.mkdir()
    original = images[1].read_bytes()
    edited = folder / images[1].name
    changes = ["case\tsha256\tbody\told\tnew"]

    def probe(label, token, replacement, selected, route):
        name, il = bodies[token]
        require(original.count(il) == 1 and len(il) == len(replacement) and il != replacement, label + " edit")
        edited.write_bytes(original.replace(il, replacement, 1))
        changed = digest(edited)
        metadata = {**bodies, token: (name, replacement)}
        changes.append(f"{label}\t{changed}\t{token}\t{il.hex()}\t{replacement.hex()}")
        check(hosts, folder, label, [images[0], edited], app, selected, cases, sites, metadata, specs, route, changed)

    # Only the constructor's first ldarg changes. Returning these low words
    # as copies of the high words requires executing the actual stfld body.
    by_name = {m: k for k, (m, _) in bodies.items() if m.endswith("::.ctor")}
    signed, unsigned = (by_name["System." + owner + "::.ctor"] for owner in ("Int128", "UInt128"))
    code, other = (bodies[key][1] for key in (signed, unsigned))
    require(len(code) == len(other) == 15 and code[:3] == b"\x02\x04\x7d" and code[7:10] == b"\x02\x03\x7d",
            "wrong UInt64 pair layout")
    signed_set = {k: v for k, v in rows.items() if cases[k] == ("Int128", "Int64", "CreateChecked")}
    changed = {k: [-1 if x < 0 else 0 for x in INPUTS] for k in signed_set}
    probe("word-source", signed, code[:1] + b"\x03" + code[2:], changed, "linked")
    probe("duplicate-field", signed, code[:3] + code[10:14] + code[7:], signed_set, "invalid")
    probe("foreign-field", signed, code[:3] + other[3:7] + code[7:], signed_set, "invalid")

    unsigned_set = {k: v for k, v in rows.items() if cases[k] == ("UInt128", "Int32", "CreateChecked")}
    raw = b"\x73" + bytes.fromhex(unsigned)[::-1]
    operators = [(token, il) for token, (name, il) in bodies.items()
                 if name == "System.UInt128::op_CheckedExplicit" and il.startswith(b"\x02\x16\x2f")
                 and il.endswith(b"\x16\x6a\x02\x6e" + raw + b"\x2a")]
    require(len(operators) == 1, "ambiguous checked conversion")
    token, il = operators[0]
    probe("foreign-ctor", token, il.replace(raw, b"\x73" + bytes.fromhex(signed)[::-1]), unsigned_set, "reject")

    # These signatures are the two generic static MemberRefs emitted in
    # Int128 then UInt128 order. The owner and MethodSpec remain unchanged.
    client = app.read_bytes()
    matches = re.findall(rb"\x10\x01\x01\x11[\x01-\x7f]\x1e\x00", client)
    require(len(matches) == 2 and matches[0] != matches[1], "ambiguous wide MemberRef")
    source, other = matches
    bad = folder / app.name
    bad.write_bytes(client.replace(source, other, 1))
    changes.append(f"foreign-return\t{digest(bad)}\tMemberRef\t{source.hex()}\t{other.hex()}")
    check(hosts, folder, "foreign-return", images, bad, signed_set, cases, sites, bodies, specs, "reject")
    (folder / "changes.tsv").write_text("\n".join(changes) + "\n", encoding="ascii")


def verify(hosts, runtime, out, before, removed):
    images = [runtime / name for name in IMAGES]
    for path in images:
        require(digest(path) == IMAGES[path.name], "wrong runtime image " + path.name)
    out.mkdir(parents=True)
    app, cases = prepare(out)
    rows, sites, bodies, specs = inspect(out, cases)
    jobs = [(hosts, "normal", images, "linked"), (hosts, "reverse", images[::-1], "linked")]
    if before:
        jobs.append((before, "prior", images, "before"))
    if removed:
        jobs.extend([(removed, "removed", images, "linked"), (removed, "removed-reverse", images[::-1], "linked"),
                     (removed, "absent", [], "reject"), (removed, "no-core", images[:1], "reject"),
                     (removed, "no-facade", images[1:], "reject")])
    files = [*images, app, out / "oracle.tsv", out / "sites.tsv"]
    for pair in dict.fromkeys(job[0] for job in jobs):
        files.extend([pair / "priority_plain.exe", pair / "bcl_audit_host.exe"])
    budget = hosts / "wide_create_budget.exe"
    if budget.exists():
        files.append(budget)
    hashes = {p: digest(p) for p in files}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    for pair, label, dependencies, route in jobs:
        check(pair, out, label, dependencies, app, rows, cases, sites, bodies, specs, route)
        if route == "linked" and label != "normal":
            for suffix in ("managed.tsv", "dispatch.tsv", "results.tsv"):
                require(digest(out / ("normal." + suffix)) == digest(out / (label + "." + suffix)),
                        label + " changed " + suffix)
    mutations(hosts, out, images, app, rows, cases, sites, bodies, specs)
    if budget.exists():
        p = subprocess.run([budget, app, *images], capture_output=True, timeout=90)
        (out / "budget.log").write_bytes(p.stdout + p.stderr)
        p.check_returncode()
    require(all(digest(path) == expected for path, expected in hashes.items()), "input changed during test")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True, help="NovaCLR ordinary and audit host directory")
    parser.add_argument("--runtime", type=Path, required=True, help="Microsoft.NETCore.App 10.0.14")
    parser.add_argument("--out", type=Path, required=True, help="unused output directory")
    parser.add_argument("--before", type=Path, help="optional pre-migration baseline")
    parser.add_argument("--removed", type=Path, help="optional build without old native fallback")
    options = parser.parse_args()
    verify(options.hosts, options.runtime, options.out, options.before, options.removed)
