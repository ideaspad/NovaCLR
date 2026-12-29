"""TASK-054 Decimal Clamp across a real application DLL, Windows x64 10.0.14.

python -B tests/compat/bcl_audit/decimal_exceptions.py --hosts HOSTS --runtime FX --out NEW --phase baseline
baseline requires the old direct message and rejects cross-image Decimal before dispatch.
prefer requires linked Clamp with loaded images and the old direct path without them.
removed also requires dependency-free direct calls to fail. All modes run the Int32 control.
Use --legacy-length for removed captures made before String.get_Length migrated.
baseline and prefer always use the historical getter. Keep every generated file. A zero exit in baseline does not certify Decimal execution.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import re
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, TARGETS, answers, check_messages, digest, entries
from decimal_scale import LinkedFrame, capture, table
from external_cases import build
from linked_events import LinkedEvent
from migration import require
from scalar_cases import reference
from scale_proof import route as scale_route
from scale_returns import review_scale


APIS = {"MathClamp": ("Math", "decimal"), "DecimalClamp": ("decimal", "decimal"),
        "Control": ("Math", "int")}
HELPER = "06000693"
HR = -2147024809


def bridge_source():
    code = ["using System;", "public static class Bounds {"]
    for key, (owner, t) in APIS.items():
        # External handlers only need primitive locals and by-value parameters.
        args = f"({t} value, {t} lo, {t} hi)"
        call = f"{owner}.Clamp(value, lo, hi)"
        code.append(f"""
    public static {t} {key}{args} => {call};
    public static {t} {key}Handled{args} {{
        int order = 1;
        {t} result = value;
        try {{ result = {call}; }}
        catch (ArgumentException) {{ order = 2; }}
        finally {{ order = order * 7 + 1; }}
        return order == 15 ? lo : order == 8 ? result : hi;
    }}
    public static {t} {key}Rethrow{args} {{
        try {{ return {call}; }}
        catch (ArgumentException) {{ throw; }}
    }}
""")
    return "\n".join(code + ["}"])


def cases():
    for name, key, body in entries(True):
        if "Word" in name:
            continue
        owner = APIS[key][0]
        yield "direct", name, key, "", body
        yield "foreign", "Cross" + name, key, "", body.replace(owner + ".Clamp(", "Bounds." + key + "(")
    for key, (_, t) in APIS.items():
        group = "control" if t == "int" else "foreign"
        prefix = "Cross" + key
        suffix = "m" if t == "decimal" else ""
        # Invalid for inputs 1 and int.MaxValue; the intervening calls must recover.
        mixed = f"0{suffix}, x > 0 ? 2{suffix} : -1{suffix}, 1{suffix}"
        normal = f"3{suffix}, -1{suffix}, 1{suffix}"
        invalid = "0m, 1.0000m, -0.50m" if suffix else "0, 1, -1"

        def result(method, values):
            call = f"Bounds.{key}{method}({values})"
            return f"decimal.GetBits({call})[0]" if suffix else call

        for method in ("", "Rethrow"):
            body = "try { return " + result(method, invalid) + "; } " + """
        catch (ArgumentOutOfRangeException) { return -2; }
        catch (ArgumentException e) {
            return e.ParamName == null && e.InnerException == null && e.GetBaseException() == e
                ? e.HResult : -3;
        }"""
            yield group, prefix + (method or "Identity"), key, method, body
        yield group, prefix + "Handled", key, "Handled", "return " + result("Handled", mixed) + ";"
        counter = "effects" + key
        yield group, prefix + "Escape", key, "", (
            f"{counter}++; try {{ return {result('', mixed)} + {counter}; }} finally {{ {counter} += 10; }}")
        yield group, prefix + "Read", key, None, f"return {counter};"
        yield group, prefix + "After", key, "", "return " + result("", normal) + ";"


# Resolve each caller's actual metadata operand in its own module. Also verify the
# CoreLib forwarding call, closed helper MethodSpec, and the helper's throw opcode.
ORACLE = r"""
    private static void Site(string label, System.Reflection.MethodInfo caller,
                             Type owner, string name, Type number)
    {
        var il = caller.GetMethodBody().GetILAsByteArray();
        int count = 0;
        for (int i = 0; i + 4 < il.Length; i++) {
            if (il[i] != 0x28 || !(il[i + 4] is 0x0A or 0x06 or 0x2B)) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            var m = caller.Module.ResolveMethod(raw) as System.Reflection.MethodInfo;
            if (m == null || m.DeclaringType != owner || m.Name != name) continue;
            bool helper = name == "ThrowMinMaxException";
            if (!m.IsStatic || m.ReturnType != (helper ? typeof(void) : number) ||
                m.GetParameters().Length != (helper ? 2 : 3)) throw new Exception(label);
            foreach (var p in m.GetParameters()) if (p.ParameterType != number) throw new Exception(label);
            if (helper && (!m.IsGenericMethod || m.GetGenericArguments()[0] != number ||
                           m.GetMethodBody().GetILAsByteArray()[0x1b] != 0x7a)) throw new Exception(label);
            Console.Error.WriteLine($"{label}\t{caller.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                                    $"{m.MetadataToken:X8}\t{owner.FullName}::{name}");
            count++;
        }
        if (count != 1) throw new Exception(label);
    }

    private static void Write(string name, Converter<int, int> method)
    {
        Console.Write("Entry\t" + name);
        foreach (int x in new[] {0, 1, -1, int.MinValue, int.MaxValue}) {
            try { Console.Write("\t" + method(x)); }
            catch (ArgumentException e) when (e.GetType() == typeof(ArgumentException)) {
                Console.Error.WriteLine($"escape\t{name}\t{x}\t{e.GetType().FullName}\t{e.HResult}");
                Console.Write("\t0");
            }
        }
        Console.WriteLine();
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        var core = typeof(object).Module;
        var forward = (System.Reflection.MethodInfo)core.ResolveMethod(0x06000416);
        var dec = (System.Reflection.MethodInfo)core.ResolveMethod(0x06000653);
        var i32 = (System.Reflection.MethodInfo)core.ResolveMethod(0x06000656);
        Site("forward", forward, typeof(Math), "Clamp", typeof(decimal));
        Site("decHelper", dec, typeof(Math), "ThrowMinMaxException", typeof(decimal));
        Site("intHelper", i32, typeof(Math), "ThrowMinMaxException", typeof(int));
"""


def prepare(out):
    bridge = build(out / "bridge", "Bounds", bridge_source(), PROJECT)
    code = ["using System;", "using System.Globalization;", "public static class Entry {"]
    checks = []
    for key, (owner, t) in APIS.items():
        code.append(f"    private static int effects{key};")
        for suffix in ("", "Handled", "Rethrow"):
            method = key + suffix
            checks.append(f'        Site("{method}", typeof(Bounds).GetMethod("{method}"), '
                          f'typeof({owner}), "Clamp", typeof({t}));')
    groups = {"direct": [], "control": [], "foreign": []}
    routes = {}
    for group, name, key, suffix, body in cases():
        owner, t = APIS[key]
        routes[name] = (key, suffix)
        groups[group].append(name)
        code.append(f"    public static int {name}(int x) {{ {body} }}")
        checks.append(f'        Write("{name}", {name});')
        if suffix is not None:
            if group != "direct":
                owner, suffix = "Bounds", key + suffix
            checks.append(f'        Site("{name}", typeof(Entry).GetMethod("{name}"), '
                          f'typeof({owner}), "{suffix or "Clamp"}", typeof({t}));')
    project = "<OutputType>Exe</OutputType>" + PROJECT + reference("Bounds", "bridge")
    caller = build(out / "caller", "DecimalExceptions", "\n".join(code + [ORACLE, *checks, "    }", "}"]), project)
    require(digest(caller.with_name(bridge.name)) == digest(bridge), "reference DLL copy changed")
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller], capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "oracle.log").write_bytes(proc.stderr)
    require(proc.returncode == 0, "reference failed, see oracle.log")
    core, *lines = proc.stderr.decode("utf-8").splitlines()
    require(digest(Path(core)) == CORE, "reference CoreLib mismatch")
    escapes = [line.split("\t")[1:] for line in lines if line.startswith("escape\t")]
    require(escapes == [[name, str(x), "System.ArgumentException", str(HR)]
                        for name in routes if name.endswith("Escape") for x in INPUTS if x > 0],
            "unexpected escaping exception or HResult")
    metadata = [line.split("\t") for line in lines if not line.startswith("escape\t")]
    sites = {name: row for name, *row in metadata}
    require(len(sites) == len(metadata) == len(routes) - 3 + 12, "missing or duplicate metadata")
    rows = [line.split("\t") for line in proc.stdout.decode("ascii").splitlines()]
    require([r[1] for r in rows if len(r) == 7 and r[0] == "Entry"] == list(routes)
            and len(rows) == len(routes) == 66, "oracle row inventory")
    oracle = {r[1]: list(map(int, r[2:])) for r in rows}
    for name, (key, suffix) in routes.items():
        if suffix is None:
            require(oracle[name] == [55] * 5, "wrong counter reference")
            continue
        if name.endswith(("Identity", "HResult", "Rethrow")):
            require(oracle[name] == [HR] * 5, "wrong typed exception reference")
        leaf = sites[key + suffix]
        require(leaf[3] == ("06000656" if key == "Control" else TARGETS[key][2]), "wrong Clamp overload")
        target = [leaf[0], "Bounds::" + key + suffix] if name.startswith("Cross") else leaf[3:]
        require(sites[name][3:] == target, "wrong application method")
    require(sites["forward"][3] == "06000653" and
            all(sites[k][3] == HELPER for k in ("decHelper", "intHelper")), "wrong CoreLib closure")
    return caller, bridge, groups, routes, sites, oracle


def outcomes(name, x):
    fault = not name.endswith("After") and (x > 0 or not name.endswith(("Handled", "Escape")))
    return ("unwind" if fault and not name.endswith("Handled") else "return",
            "unwind" if fault else "return")


# Audited Release images shared by baseline, prefer and removed. In DecimalExceptions,
# each Read is ldsfld <effects...>; ret. In Bounds, all three catch bodies are
# pop; rethrow (FE 1A at IL_000C). Require review if either generated PE changes.
CALLER_SHA = "ed57705863873f01b151aaad79c0eb893e13f384ed54adae1ac01797d7ff0845"
BOUNDS_SHA = "f1107e7f150d07e367603163e268be06ac50254c31d735147898b8683f87328c"
READ_SITES = {
    "CrossMathClampRead": ("06000035", "04000001"),
    "CrossDecimalClampRead": ("0600003B", "04000002"),
    "CrossControlRead": ("06000041", "04000003"),
}


def decimal_path(frame, name, x, key):
    # Check every MethodDef, operand, VM boundary, return and throw against
    # reviewed CoreLib IL. Then choose among legal branches using the source
    # operands of cases(), independently of the actual event stream.
    review_scale(frame, defaultdict(set), Counter(), Counter(), Counter(), Counter())
    if name.endswith(("Handled", "Escape")):
        args = ("0m", "2m" if x > 0 else "-1m", "1m")
    elif name.endswith("After"):
        args = ("3m", "-1m", "1m")
    else:
        args = ("0m", "1.0000m", "-0.50m")
    api = APIS[key][0]
    expected = scale_route("scale", api, args, Counter())
    pending = [(frame, expected)]
    while pending:
        node, edge = pending.pop()
        require(node.row[6] == edge.target and node.outcome == edge.kind and
                [c.row[3] for c in node.children] == [f"IL_{c.offset:04X}" for c in edge.children],
                f"{name}/{x}: wrong Decimal.Clamp input path")
        pending.extend((child, spec) for child, spec in zip(node.children, edge.children, strict=True)
                       if isinstance(child, LinkedFrame))


def verify_frame(root, name, x, key, suffix, sites, client, bridge):
    entry = "Entry::" + name
    outer, inner = outcomes(name, x)

    def check(frame, site, source, target, outcome):
        expected = (entry, source, *site[:3], target, *site[3:])
        require(isinstance(frame, LinkedFrame) and frame.row == expected and frame.outcome == outcome,
                f"{name}/{x}: wrong target, caller, operand or outcome for {expected[-1]}")

    frame = root
    if name.startswith("Cross"):
        check(root, sites[name], client, bridge, outer)
        require(len(root.children) == 1 + int(suffix == "Rethrow"), name + " wrong bridge path")
        frame = root.children[0]
        check(frame, sites[key + suffix], bridge, CORE, inner)
        if suffix == "Rethrow":
            token, owner = root.row[6:]
            site = (entry, bridge, token, "IL_000C", "00000000", bridge, token, owner)
            require(root.children[1] == LinkedEvent(site, "rethrow"), name + " wrong rethrow")
    else:
        check(frame, sites[name], client, CORE, inner)
    if key != "Control":
        decimal_path(frame, name, x, key)
    else:
        require(len(frame.children) == int(inner == "unwind"), name + " wrong Int32 Clamp path")
    if key == "DecimalClamp":
        require(len(frame.children) == 1, name + " missing Decimal forwarding call")
        frame = frame.children[0]
        check(frame, sites["forward"], CORE, CORE, inner)
    events = list(frame.events())
    require(all(e.row[5] == CORE for e in events), name + " wrong implementation")
    throws = [e.row for e in events if e.event == "throw"]
    helpers = [child for child in frame.children if isinstance(child, LinkedFrame) and child.row[6] == HELPER]
    if inner == "return":
        require(not helpers and not throws, name + " unexpected exception")
        return
    require(len(helpers) == 1, name + " expected one throw helper")
    check(helpers[0], sites["intHelper" if key == "Control" else "decHelper"], CORE, CORE, "unwind")
    require(throws == [(entry, CORE, HELPER, "IL_001B", "00000000", CORE, HELPER,
                        "System.Math::ThrowMinMaxException")], name + " wrong throw origin")
    services = [(e.row[2], e.row[3], e.row[6], e.row[7]) for e in helpers[0].events() if e.event == "service"]
    require(services == [("060020DB", "IL_0005", "06001F56", "System.SR::GetResourceString"),
                         (HELPER, "IL_0011", "06001F58", "System.SR::Format"),
                         (HELPER, "IL_0016", "06000C87", "System.ArgumentException::.ctor")],
            name + " wrong exception service path")


# The pinned CALLER_SHA has one callvirt to the getter in each message
# length/character probe. The switch constants change the offset in CharN.
LENGTH = "System.String::get_Length"
LENGTH_DEF = "060009E2"
LENGTH_REF = "0A000014"


def length_site(name):
    if name.endswith("Length"):
        return "IL_0032"
    if "Char" in name:
        return {"0": "IL_0056", "5": "IL_0057"}.get(name.split("Char")[1], "IL_005B")
    return None


def verify_paths(names, route, traces, frames, routes, sites, client, bridge, linked_length):
    require(client == CALLER_SHA and bridge == BOUNDS_SHA, "unreviewed exception test images")
    require(names and len(set(names)) == len(names), "empty or duplicate exception cases")
    reads = []
    for name in names:
        if routes[name][1] is None:
            token, field = READ_SITES[name]
            entry = "Entry::" + name
            reads.extend([[entry, "IL_0000", "7E", field, entry, token]] * len(INPUTS))
    if route == "reject":
        require(not frames and traces == reads, "rejected graph ran or wrong Read dispatch")
        return
    require([r for r in traces if r[4].endswith("Read")] == reads, "wrong Read dispatch")
    if route == "managed":
        require(not any(r[2:4] == ["100C7", "0000002B"] for r in traces), "native Clamp used")
    calls = iter(frames)
    dispatch_sites = set()
    expected = []
    for name in names:
        key, suffix = routes[name]
        if suffix is None:
            continue
        token, site, raw, target, owner = sites[name]
        entry = "Entry::" + name
        dispatch_sites.add((entry, token, site))
        getter = length_site(name)
        if getter:
            dispatch_sites.add((entry, token, getter))
        for x in INPUTS:
            expected.append([entry, site, "28", raw, entry, token])
            if route == "legacy":
                expected.append([entry, site, "100C7", TARGETS[key][3], entry, token])
            else:
                event = "20001" if outcomes(name, x)[0] == "unwind" else "20000"
                expected.append([owner, site, event, target, entry, token])
                verify_frame(next(calls, None), name, x, key, suffix, sites, client, bridge)
            if getter:
                expected.append([entry, getter, "6F", LENGTH_REF, entry, token])
                if linked_length:
                    expected.append([LENGTH, getter, "20000", LENGTH_DEF, entry, token])
                    row = (entry, client, token, getter, LENGTH_REF, CORE, LENGTH_DEF, LENGTH)
                    require(next(calls, None) == LinkedFrame(row, "return", ()),
                            f"{name}/{x}: wrong String.Length root")
                else:
                    expected.append([entry, getter, "1000D", "00000000", entry, token])
    rows = [r for r in traces if (r[4], r[5], r[1]) in dispatch_sites
            or r[0] == LENGTH or r[2] == "1000D" or r[3] in (LENGTH_REF, LENGTH_DEF)]
    require(rows == expected, "wrong Clamp or String.Length dispatch")
    require(next(calls, None) is None, "extra managed call")


def verify_results(out, label, names, route, observed, oracle, sites):
    log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
    expected_origins = []
    for name in names:
        wanted = answers(name, oracle[name], route)
        if name.endswith("Read") and route == "reject":
            wanted = [(0, 0)] * 5
        if name.endswith("Escape") and route == "managed":
            for i, x in enumerate(INPUTS):
                if x > 0:
                    wanted[i] = (-2147483648, 6)
                    token, site = sites[name][:2]
                    expected_origins.append((name, str(x), f"0x{token} {site}: System.ArgumentException "
                        f"[DecimalExceptions.dll!Entry.{name}] origin=0x{HELPER} IL_001B "
                        "[System.Private.CoreLib.dll!System.Math.ThrowMinMaxException]"))
        got = [observed[name, x] for x in INPUTS]
        require(got == wanted, f"{label}/{name}: {got}, expected {wanted}, see {out}")
    origins = re.findall(r"^Entry::(\w+) input=(-?\d+) expected=0 actual=-2147483648 status=6\n"
                         r"  invoke: ([^\n]+)$", log, flags=re.MULTILINE)
    require(origins == expected_origins and f"exceptions={len(origins)}\n" in log, label + " wrong ABI origin")


def verify(hosts, runtime, out, phase, legacy_length=False):
    linked_length = phase == "removed" and not legacy_length
    fx = [runtime / f for f in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "expected Windows x64 10.0.14")
    out.mkdir(parents=True)
    caller, bridge, groups, routes, sites, oracle = prepare(out)
    client, library = digest(caller), digest(bridge)
    files = [caller, bridge, *fx, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe",
             out / "oracle.tsv", out / "oracle.log", Path(__file__)]
    hashes = {f: digest(f) for f in files}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    # Run controls first. Even a not-yet-implemented build should leave both fault logs.
    loaded = [bridge, *fx]
    short = [n for n in groups["foreign"] if n.endswith(("Escape", "Read", "After"))]
    jobs = [
        ("control", groups["control"], loaded, "managed"),
        ("direct", groups["direct"], fx, "legacy" if phase == "baseline" else "managed"),
        ("foreign", groups["foreign"], loaded, "reject" if phase == "baseline" else "managed"),
        ("no-bridge", short, fx, "reject"),
        ("bridge-only", short, [bridge], "reject"),
        ("no-core", short, [bridge, fx[0]], "reject"),
        ("no-facade", short, [bridge, fx[1]], "reject"),
        ("absent", groups["direct"], [], "reject" if phase == "removed" else "legacy"),
    ]
    results = []
    for label, names, images, route in jobs:
        observed, trace, frames = capture(hosts, images, out, caller, label, names, oracle)
        table(out / (label + ".results.tsv"), "entry input expected actual_or_sentinel status",
              ((n, x, v, *observed[n, x]) for n in names for x, v in zip(INPUTS, oracle[n])))
        if label in ("direct", "foreign", "absent"):
            # A pre-execution refusal has no message; never synthesize one from its oracle row.
            if all(status == 0 for (_, status) in observed.values()) or (
                    label == "foreign" and all(observed[n, x][1] == 0 for n in names for x in INPUTS
                                                if not n.endswith("Escape"))):
                stripped = {n.removeprefix("Cross"): oracle[n] for n in names}
                values = {(n.removeprefix("Cross"), x): v for (n, x), v in observed.items()}
                check_messages(out, label, stripped, values)
        results.append((label, names, route, observed, trace, frames))
    summary = []
    for label, names, route, observed, trace, frames in results:
        verify_results(out, label, names, route, observed, oracle, sites)
        verify_paths(names, route, trace, frames, routes, sites, client, library, linked_length)
        codes = [s for v, s in observed.values()]
        summary.append((phase, label, route, len(codes), codes.count(0), codes.count(5), codes.count(6),
                        len(frames), sum(e.event == "throw" for root in frames for e in root.events())))
        print(f"PASS {phase} {label}: {route}, rows={len(codes)}, linked_roots={len(frames)}")
    require(all(digest(p) == sha for p, sha in hashes.items()), "inputs changed during run")
    table(out / "summary.tsv", "phase case route rows status0 status5 status6 linked_roots throws", summary)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out"):
        parser.add_argument("--" + option, required=True, type=Path)
    parser.add_argument("--phase", choices=("baseline", "prefer", "removed"), required=True)
    parser.add_argument("--legacy-length", action="store_true")
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve(), options.phase, options.legacy_length)
