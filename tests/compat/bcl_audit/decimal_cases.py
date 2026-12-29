"""TASK-054 Decimal differential and actual Windows x64 dispatch, .NET 10.0.14.

python -B tests/compat/bcl_audit/decimal_cases.py --hosts HOSTS --runtime FX --out NEW --phase baseline
Use --phase prefer or removed for the same corpus after enabling or removing the fallback.
--clamp selects the independent Clamp corpus. Its phase refers only to those two overloads.
A baseline pass reproduces the legacy path, including the known Clamp message difference.
"""
import argparse
import csv
import hashlib
from pathlib import Path
import re
import subprocess

from external_cases import build
from math_cases import choose
from migration import require
from scalar_cases import args, reference

# Windows x64 implementation images recorded in docs/evidence/bcl-054/loads.csv.
IMAGES = {
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
}
CORE = IMAGES["System.Private.CoreLib.dll"]
INPUTS = (0, 1, -1, -2147483648, 2147483647)
# C# owner, operation, MethodDef in the locked CoreLib, legacy Decimal operation.
TARGETS = {
    "MathAbs": ("Math", "Abs", "06000636", "00000012"),
    "DecimalAbs": ("decimal", "Abs", "06000420", "00000012"),
    "DecimalCopySign": ("decimal", "CopySign", "06000417", "0000002A"),
    "MathClamp": ("Math", "Clamp", "06000653", "0000002B"),
    "DecimalClamp": ("decimal", "Clamp", "06000416", "0000002B"),
}
LEGACY = "Value does not fall within the expected range."
PROJECT = "<LangVersion>14</LangVersion><PathMap>$(MSBuildProjectDirectory)=/_</PathMap></PropertyGroup>"
BRIDGE = """using System;
public static class DecimalBridge
{
    public static decimal MathAbs(decimal value) => Math.Abs(value);
    public static decimal DecimalAbs(decimal value) => decimal.Abs(value);
    public static decimal DecimalCopySign(decimal value, decimal sign) => decimal.CopySign(value, sign);
}
"""


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def entries(clamp):
    # Distinguish sign from numerical value and preserve each coefficient word, including high bits.
    minus_zero = "new decimal(0,0,0,true,28)"
    plus_zero = "new decimal(0,0,0,false,9)"
    wide = "new decimal(-2023406815,1985229328,-19088744,true,28)"
    lowest = "new decimal(-1,-1,-1,true,0)"
    large = "new decimal(305419896,-1985229329,324508639,false,19)"
    values = choose([minus_zero, plus_zero, wide, lowest, large])
    signs = choose([plus_zero, minus_zero, plus_zero, minus_zero, minus_zero])
    for key, (owner, op, _, _) in TARGETS.items():
        if (op == "Clamp") != clamp:
            continue
        target = owner + "." + op
        if not clamp:
            operands = values + (", " + signs if op == "CopySign" else "")
            for foreign in (False, True):
                callee = "DecimalBridge." + key if foreign else target
                prefix = ("Foreign" if foreign else "Direct") + key
                for index in range(4):
                    code = f"return decimal.GetBits({callee}({operands}))[{index}];"
                    yield prefix + f"Word{index}", key, code
            continue
        # Strict inequalities must choose the bound. Ties keep the input representation.
        bounds = choose([plus_zero, minus_zero, wide, lowest, large])
        ranged = choose([minus_zero, "1.00m", "-0.5000m", lowest, large])
        for label, operands in (("Range", f"{ranged}, -0.50m, 1.0000m"),
                                ("Equal", f"{values}, {bounds}, {bounds}")):
            for index in range(4):
                code = f"return decimal.GetBits({target}({operands}))[{index}];"
                yield key + label + f"Word{index}", key, code
        reverse = "try { return decimal.GetBits(" + target + "(0m, 1.0000m, -0.50m))[0]; } "
        reverse += "catch (ArgumentException e) { "
        yield key + "HResult", key, reverse + "return e.HResult; }"
        yield key + "Length", key, reverse + "return e.Message.Length; }"
        for start in range(0, 50, 5):
            offset = choose([str(start + i) for i in range(5)])
            code = reverse + f"int i = {offset}; string s = e.Message; return i < s.Length ? s[i] : -1; }}"
            yield key + f"Char{start}", key, code


# Read the actual MemberRefs of the freshly compiled modules for the trace join.
ORACLE = r"""
    private static void Site(Type source, string method, Type owner, string name)
    {
        var caller = source.GetMethod(method);
        var il = caller.GetMethodBody().GetILAsByteArray();
        int count = 0;
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
            int token = BitConverter.ToInt32(il, i + 1);
            var m = caller.Module.ResolveMethod(token) as System.Reflection.MethodInfo;
            if (m == null || m.DeclaringType != owner || m.Name != name) continue;
            if (!m.IsStatic || m.ReturnType != typeof(decimal)) throw new Exception(method);
            foreach (var p in m.GetParameters())
                if (p.ParameterType != typeof(decimal)) throw new Exception(method);
            Console.Error.WriteLine($"{method}\t{caller.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                                    $"{m.MetadataToken:X8}\t{owner.FullName}::{name}");
            count++;
        }
        if (count != 1) throw new Exception(method);
    }

    private static void Row(string method, Converter<int, int> test, Type owner, string name)
    {
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + method + "\t" + string.Join("\t", Array.ConvertAll(values, test)));
        Site(typeof(Entry), method, owner, name);
    }

    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
"""


def prepare(out, clamp):
    bridge = None
    project = "<OutputType>Exe</OutputType>" + PROJECT
    checks = []
    if not clamp:
        bridge = build(out / "bridge", "DecimalBridge", BRIDGE, PROJECT)
        project += reference("DecimalBridge", "bridge")
        for key, (owner, op, _, _) in TARGETS.items():
            if op != "Clamp":
                checks.append(f'        Site(typeof(DecimalBridge), "{key}", typeof({owner}), "{op}");')
    methods = {}
    code = ["using System;", "public static class Entry", "{"]
    for method, key, body in entries(clamp):
        owner, op = TARGETS[key][:2]
        if method.startswith("Foreign"):
            owner, op = "DecimalBridge", key
        methods[method] = key
        code.append(f"    public static int {method}(int x) {{ {body} }}")
        checks.append(f'        Row(nameof({method}), {method}, typeof({owner}), "{op}");')
    source = "\n".join([*code, ORACLE, *checks, "    }", "}"])
    caller = build(out / "caller", "DecimalClient", source, project)
    if bridge:
        require(digest(caller.with_name(bridge.name)) == digest(bridge), "bridge copy drift")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, timeout=90, check=True)
    core_path, *metadata = oracle.stderr.decode("utf-8").splitlines()
    require(digest(Path(core_path)) == CORE, "oracle loaded a different CoreLib")
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="utf-8")
    sites = {name: row for name, *row in (s.split("\t") for s in metadata)}
    require(len(sites) == len(metadata) == len(methods) + (0 if clamp else 3), "metadata inventory")
    rows = [r.split("\t") for r in oracle.stdout.decode("ascii").splitlines()]
    require([r[1] for r in rows if len(r) == 7 and r[0] == "Entry"] == list(methods)
            and len(rows) == len(methods) == (40 if clamp else 24), "oracle inventory")
    for name, key in methods.items():
        owner, op, token, _ = TARGETS[key]
        site = key if name.startswith("Foreign") else name
        typename = "System.Math" if owner == "Math" else "System.Decimal"
        require(sites[site][3:] == [token, typename + "::" + op], "wrong target " + name)
        if site == key:
            require(sites[name][3:] == [sites[key][0], "DecimalBridge::" + key], "wrong wrapper")
    return caller, bridge, methods, sites, {r[1]: list(map(int, r[2:])) for r in rows}


def invoke(hosts, out, label, images, caller, selected):
    cases = out / (label + ".tsv")
    cases.write_text("".join(f"Entry\t{name}\t" + "\t".join(map(str, values)) + "\n"
                             for name, values in selected.items()), encoding="ascii")
    dispatch = out / (label + ".dispatch.tsv")
    managed = out / (label + ".managed.tsv")
    outputs = []
    for host in ("priority_plain", "bcl_audit_host"):
        traces = [dispatch, managed] if host == "bcl_audit_host" else []
        proc = subprocess.run([hosts / (host + ".exe"), *args(images), caller, cases, *traces],
                              capture_output=True, timeout=180)
        log = proc.stdout + proc.stderr
        (out / (label + "." + host + ".log")).write_bytes(log)
        require(b"sentinel overwritten" not in log, label + " output corruption")
        outputs.append((proc.returncode, log))
    require(outputs[0] == outputs[1], label + " host disagreement")
    status, data = outputs[0]
    log = data.decode("utf-8")
    require(f"methods={len(selected)} rows={len(selected) * 5} exceptions=0" in log, label + " counts")
    # Positive rows are silent apart from one PASS per method. The host prints every mismatch.
    actual = {(name, x): (value, 0) for name, values in selected.items() for x, value in zip(INPUTS, values)}
    failures = set()
    pattern = r"Entry::(\w+) input=(-?\d+) expected=(-?\d+) actual=(-?\d+) status=(\d+)"
    for name, x, wanted, got, code in re.findall(pattern, log):
        index = name, int(x)
        require(index not in failures and actual[index] == (int(wanted), 0), label + " unexpected row")
        failures.add(index)
        actual[index] = int(got), int(code)
    passed = [n for n in selected if not any((n, x) in failures for x in INPUTS)]
    require(status == int(bool(failures)) and re.findall(r"PASS Entry::(\w+) 5", log) == passed,
            label + " inconsistent host result")
    with (out / (label + ".results.tsv")).open("w", encoding="ascii", newline="") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow(("entry", "input", "expected", "actual_or_sentinel", "abi_status"))
        for name, values in selected.items():
            for x, wanted in zip(INPUTS, values):
                writer.writerow((name, x, wanted, *actual[name, x]))
    return actual, [line.split("\t") for line in dispatch.read_text().splitlines()], managed


def answers(name, expected, route):
    if route == "reject":
        return [(2147483647 if value == -2147483648 else -2147483648, 5) for value in expected]
    if route == "legacy" and name.endswith("Length"):
        return [(len(LEGACY), 0)] * 5
    if route == "legacy" and "Char" in name:
        start = int(name.split("Char")[1])
        return [(ord(LEGACY[i]) if i < len(LEGACY) else -1, 0) for i in range(start, start + 5)]
    return [(value, 0) for value in expected]


def check_messages(out, label, selected, observed):
    # The value is fixed at 0m. The five public-ABI inputs select five UTF-16 positions per method.
    with (out / (label + ".messages.tsv")).open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow(("api", "source", "length", "message"))
        for key in ("DecimalClamp", "MathClamp"):
            require(selected[key + "HResult"] == [-2147024809] * 5, "wrong reference exception")
            for source in ("oracle", "NovaCLR"):
                def read(method):
                    if source == "oracle":
                        return selected[method]
                    return [observed[method, x][0] for x in INPUTS]

                counts = read(key + "Length")
                n = counts[0]
                codes = [value for i in range(0, 50, 5) for value in read(key + f"Char{i}")]
                require(counts == [n] * 5 and 0 < n < 50 and all(0 <= c <= 65535 for c in codes[:n])
                        and codes[n:] == [-1] * (50 - n), "incomplete message " + key)
                message = "".join(map(chr, codes[:n]))
                writer.writerow((key, source, n, message))


def expected_events(name, key, sites, client, library):
    # Match the entire nested frame sequence including the constructor's actual IL.
    # MethodDefs 06000398 and 06000420 are in the locked CoreLib, not in either user DLL.
    entry = "Entry::" + name
    frames = []
    if name.startswith("Foreign"):
        frames.append([entry, client, *sites[name][:3], library, *sites[name][3:]])
        source, site = library, sites[key]
    else:
        source, site = client, sites[name]
    frames.append([entry, source, *site[:3], CORE, *site[3:]])
    if key == "MathAbs":
        frames.append([entry, CORE, "06000636", "IL_0001", "06000420", CORE, "06000420",
                       "System.Decimal::Abs"])
    token, offset = ("06000417", "IL_001B") if key == "DecimalCopySign" else ("06000420", "IL_000E")
    frames.append([entry, CORE, token, offset, "06000398", CORE, "06000398", "System.Decimal::.ctor"])
    return [row + ["enter"] for row in frames] + [row + ["return"] for row in reversed(frames)]


def value_dispatch(name, site, constructors=(), legacy=None):
    """Immediate caller dispatch, including any Decimal construction and GetBits boundaries."""
    entry = "Entry::" + name
    token, offset, operand, target, owner = site

    def builtin(pos, opcode, member, operation):
        il = f"IL_{pos:04X}"
        yield [entry, il, opcode, member, entry, token]
        yield [entry, il, "100C7", f"{operation:08X}", entry, token]

    # In both Release callers, the five-part .ctor and GetBits are MemberRefs
    # 0D and 0F. Identity.Mixed additionally uses 11 for Decimal(int).
    for pos, member, operation in constructors:
        yield from builtin(pos, "73", member, operation)
    yield [entry, offset, "28", operand, entry, token]
    if legacy is None:
        yield [owner, offset, "20000", target, entry, token]
    else:
        yield [entry, offset, "100C7", legacy, entry, token]
    if constructors:
        yield from builtin(int(offset[3:], 16) + 5, "28", "0A00000F", 9)


def sign_dispatch(names, methods, sites, route):
    # Release IL for entries(False). Roslyn emits each five-way choose in
    # reverse input order. The second choose exists only on CopySign callers.
    values = (0x64, 0x57, 0x4A, 0x31, 0x25)
    signs = (0xB6, 0xA9, 0x9C, 0x8F, 0x82)
    for name in names:
        key = methods[name]
        legacy = TARGETS[key][3] if route == "legacy" else None
        for value, sign in zip(values, signs, strict=True):
            parts = [value, sign] if key == "DecimalCopySign" else [value]
            constructors = [(pos, "0A00000D", 4) for pos in parts]
            yield from value_dispatch(name, sites[name], constructors, legacy)


def check_dispatch(trace, names, methods, sites, route):
    if all(TARGETS[methods[name]][1] != "Clamp" for name in names):
        require(trace == list(sign_dispatch(names, methods, sites, route)), "wrong sign dispatch sequence")
        return
    # Join on method, caller token, IL offset and raw operand so construction and GetBits
    # cannot be counted as a migrated numeric operation.
    for name in names:
        entry = "Entry::" + name
        token, site, operand, target, owner = sites[name]
        call = [entry, site, "28", operand, entry, token]
        failed = "Clamp" in name and "Word" not in name
        linked = [owner, site, "20001" if failed else "20000", target, entry, token]
        builtin = [entry, site, "100C7", TARGETS[methods[name]][3], entry, token]
        events = [row for row in trace if row[4:] == [entry, token] and row[1] == site]
        require(events == [call, linked if route == "managed" else builtin] * 5,
                f"{name}: missing {route} call pair")
    if route == "managed":
        require(not any(row[2] == "100C7" and row[3] in {t[3] for t in TARGETS.values()} for row in trace),
                "unexpected native numeric dispatch")


def clamp_dispatch(name, site, index, result, linked_length, linked_chars):
    """Immediate dispatch of one Release DecimalClient input in the locked corpus."""
    token, offset, member, target, owner = site
    entry = "Entry::" + name

    def pair(pos, opcode, operand, kind, code, callee=entry):
        il = f"IL_{pos:04X}"
        yield [entry, il, opcode, operand, entry, token]
        yield [callee, il, kind, code, entry, token]

    # Each conditional in entries(True) has five arms, emitted in reverse order.
    if "RangeWord" in name:
        parts = ((0x5B, 0x4E, 0x41, 0x31, 0x25)[index], 0x66, 0x74)
    elif "EqualWord" in name:
        first = (0x64, 0x57, 0x4A, 0x31, 0x25)[index]
        parts = (first, first + 0x69, first + 0xD2)
    else:
        yield [entry, "IL_0000", "7E", "0A000010", entry, token]
        parts = (0x0E, 0x19)
    for pos in parts:
        yield from pair(pos, "73", "0A00000D", "100C7", "00000004")

    returned = "Word" in name
    pos = int(offset[3:], 16)
    yield from pair(pos, "28", member, "20000" if returned else "20001", target, owner)
    if returned:
        yield from pair(pos + 5, "28", "0A00000F", "100C7", "00000009")
    elif name.endswith("HResult"):
        yield from pair(0x2D, "6F", "0A000011", "1004A", "00000000")
    else:
        # The catch observes Message.Length, then optionally String.Chars.
        # The Char0 and Char5 selectors have shorter integer literals.
        length = name.endswith("Length")
        pos = 0x32 if length else {0: 0x56, 5: 0x57}.get(int(name.split("Char")[1]), 0x5B)
        yield from pair(pos - (5 if length else 8), "6F", "0A000012", "10048", "00000000")
        if linked_length:
            yield from pair(pos, "6F", "0A000013", "20000", "060009E2", "System.String::get_Length")
        else:
            yield from pair(pos, "6F", "0A000013", "1000D", "00000000")
        if not length and result != -1:
            if linked_chars:
                yield from pair(pos + 12, "6F", "0A000014", "20000", "060009E1", "System.String::get_Chars")
            else:
                yield from pair(pos + 12, "6F", "0A000014", "1000E", "00000000")


def check_clamp_frames(events, names, sites, client, trace, *, linked_length=True, linked_chars=True):
    from math_proof import LinkedFrame, parse_events

    require(client == "7921d23abd3aebb76e3a95cd8553f2526395ac35c698ac379e353fb95cf3e060",
            "unexpected Clamp caller, review the Release IL offsets")
    frames = iter(parse_events(events))
    dispatch = iter(trace)
    for name, values in names.items():
        entry = "Entry::" + name
        site = sites[name]
        expected = (entry, client, *site[:3], CORE, *site[3:])
        outcome = "return" if "Word" in name else "unwind"
        for i, value in enumerate(values):
            where = f"{entry} x={INPUTS[i]}"
            observers = []
            for row in clamp_dispatch(name, site, i, value, linked_length, linked_chars):
                require(next(dispatch, None) == row, f"{where}: expected dispatch {row}")
                if row[0] in ("System.String::get_Length", "System.String::get_Chars"):
                    member = "0A000013" if row[3] == "060009E2" else "0A000014"
                    observers.append((entry, client, site[0], row[1], member, CORE, row[3], row[0]))
            frame = next(frames, None)
            require(isinstance(frame, LinkedFrame) and frame.row == expected and frame.outcome == outcome,
                    where + ": wrong Clamp target or outcome")
            children = list(frame.events())
            require(all(event.row[5] == CORE for event in children), where + ": wrong Clamp target image")
            entered = {event.row[6] for event in children if event.event == "enter"}
            required = {"06000653", "060003F3", "060003F1" if outcome == "return" else "06000693"}
            require(required <= entered, where + ": missing comparison or throw helper")
            for observer in observers:
                getter = next(frames, None)
                sequence = [(observer, "enter")]
                if observer[6] == "060009E1":
                    add = (entry, CORE, observer[6], "IL_0016", "2B0001BF", CORE, "06008364",
                           "System.Runtime.CompilerServices.Unsafe::Add")
                    sequence.append((add, "service"))
                sequence.append((observer, "return"))
                require(isinstance(getter, LinkedFrame) and
                        [(e.row, e.event) for e in getter.events()] == sequence,
                        where + ": wrong message observer after Clamp unwind")
    require(next(dispatch, None) is None, "unexpected Clamp dispatch")
    require(next(frames, None) is None, "unexpected Clamp root")


def verify(hosts, runtime, out, phase, clamp):
    fx = [runtime / name for name in IMAGES]
    for path in fx:
        require(digest(path) == IMAGES[path.name], "wrong runtime image " + path.name)
    out.mkdir(parents=True)
    caller, bridge, methods, sites, rows = prepare(out, clamp)
    client, library = digest(caller), digest(bridge) if bridge else None
    files = [hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", *fx, caller,
             out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    if bridge:
        files.append(bridge)
    hashes = {path: digest(path) for path in files}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    direct = {name: row for name, row in rows.items() if not name.startswith("Foreign")}
    foreign = {name: row for name, row in rows.items() if name.startswith("Foreign")}
    jobs = [
        ("direct", direct, fx, "legacy" if phase == "baseline" else "managed"),
        ("absent", direct, [], "reject" if phase == "removed" else "legacy"),
    ]
    if bridge:
        jobs.extend([
            ("foreign", foreign, [bridge, *fx], "reject" if phase == "baseline" else "managed"),
            ("no-bridge", foreign, fx, "reject"),
            ("bridge-only", foreign, [bridge], "reject"),
        ])
    if phase == "removed":
        jobs.extend([("no-core", direct, fx[:1], "reject"), ("no-facade", direct, fx[1:], "reject")])
    summary = ["phase\tgroup\tcase\troute\trows\tmanaged_events"]
    for label, selected, images, route in jobs:
        observed, trace, managed = invoke(hosts, out, label, images, caller, selected)
        events = [row.split("\t") for row in managed.read_text().splitlines()]
        if clamp and route != "reject":
            check_messages(out, label, selected, observed)
        for name, wanted in selected.items():
            actual = [observed[name, x] for x in INPUTS]
            require(actual == answers(name, wanted, route), f"{label}/{name}: {actual}, see {out}")
        if route == "reject":
            require(not trace and not events, label + " executed before rejection")
        else:
            check_dispatch(trace, selected, methods, sites, route)
            if route == "legacy":
                require(not events, label + " unexpectedly entered managed code")
            elif clamp:
                check_clamp_frames(events, selected, sites, client, trace,
                                   linked_length=phase == "removed" or any(r[3] == "060009E2" for r in trace),
                                   linked_chars=phase == "removed" or any(r[3] == "060009E1" for r in trace))
            else:
                expected = [row for name in selected
                            for row in expected_events(name, methods[name], sites, client, library) * 5]
                require(events == expected, label + " missing or incorrect managed chain including private .ctor")
        count = len(selected) * 5
        group = "clamp" if clamp else "sign"
        summary.append(f"{phase}\t{group}\t{label}\t{route}\t{count}\t{len(events)}")
        print(f"PASS {phase} {group} {label}: {count} rows per host, route={route}, events={len(events)}")
    require(all(digest(path) == h for path, h in hashes.items()), "inputs changed during execution")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--phase", choices=("baseline", "prefer", "removed"), required=True)
    parser.add_argument("--clamp", action="store_true", help="only test decimal.Clamp and Math.Clamp(decimal)")
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve(), options.phase, options.clamp)

