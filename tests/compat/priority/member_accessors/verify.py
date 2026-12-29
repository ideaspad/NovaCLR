"""Check registered instance properties against .NET and both native trace streams."""
import argparse
from collections import Counter
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -2147483648, 2147483647)
ENTRIES = ("Indexed", "Hidden", "SameTokens", "Simple", "Read", "Pair", "Slot", "Defaults",
           "Widen", "Derived", "LocalHidden", "PublicFlags", "Recover", "Wrapped", "Inspect", "Direct",
           "VirtualBase", "VirtualRemote", "VirtualLocal", "VirtualMixed", "VirtualLocalFinal",
           "VirtualHidden", "VirtualTwin", "AbstractRemote", "AbstractLocal")
EXCEPTIONS = {
    "WrongTarget": ("0028", "System.Reflection.TargetException"),
    "WrongCount": ("0033", "System.Reflection.TargetParameterCountException"),
    "MissingIndex": ("0019", "System.Reflection.TargetParameterCountException"),
    "NullTarget": ("0024", "System.Reflection.TargetException"),
    "BadIndex": ("0027", "System.ArgumentException"),
    "NoSetter": ("001F", "System.ArgumentException"),
    "TargetFault": ("0019", "System.Reflection.TargetInvocationException"),
    "Restricted": ("0021", "System.ArgumentException"),
}
UNSUPPORTED = {
    "DirectPrivate": ("0021", "unsupported imported property accessor"),
    "NonDefault": ("0031", "unsupported property binding options"),
}
VIRTUAL_EXCEPTIONS = {
    "WrongVirtualTarget": ("0019", "System.Reflection.TargetException"),
    "WrongAbstractTarget": ("0028", "System.Reflection.TargetException"),
}
SHAPES = {
    "Indexed": ("Set3", "Get2"),
    "Hidden": ("Set3", "Get2", "Set3", "Get2"),
    "SameTokens": ("Set3", "Set3", "Get2", "Get2"),
    "Simple": ("Set2", "Get1"),
    "Read": ("Get2",),
    "Pair": ("Set3", "Get2"),
    "Slot": ("Set6", "Get5"),
    "Defaults": ("Set3", "Get2"),
    "Widen": ("Set3", "Get2"),
    "Derived": ("Set2", "Get1"),
    "LocalHidden": ("Set3", "Get2", "Set3", "Get2"),
    "PublicFlags": ("Set6", "Get5"),
    "Recover": ("Set3", "Get2"),
    "Wrapped": ("Get1",),
    "VirtualBase": ("Set2", "Get1"),
    "VirtualRemote": ("Set2", "Get1"),
    "VirtualLocal": ("Set3", "Get2"),
    "VirtualMixed": ("Set3", "Set3", "Get2", "Get2"),
    "VirtualLocalFinal": ("Set2", "Get1"),
    "VirtualHidden": ("Set2", "Get1", "Set2", "Get1"),
    "VirtualTwin": ("Set2", "Set2", "Get1", "Get1"),
    "AbstractRemote": ("Set3", "Get2"),
    "AbstractLocal": ("Set3", "Get2"),
}
ITEM = ("Left.Branch.set_Item", "Left.Branch.get_Item")
PLAIN = ("Left.Origin.set_Plain", "Left.Origin.get_Plain")
TARGETS = {
    "Indexed": ITEM,
    "Hidden": (ITEM[0], "Left.Origin.get_Item", "Left.Origin.set_Item", ITEM[1]),
    "SameTokens": (ITEM[0], "Right.Branch.set_Item", ITEM[1], "Right.Branch.get_Item"),
    "Simple": PLAIN,
    "Read": ("Left.Origin.get_ReadOnly",),
    "Pair": ("Left.Plane.set_Tile", "Left.Plane.get_Tile"),
    "Slot": ITEM,
    "Defaults": ITEM,
    "Widen": ITEM,
    "Derived": PLAIN,
    "LocalHidden": ("MemberClient.Concrete.set_Item", ITEM[1], ITEM[0], "MemberClient.Concrete.get_Item"),
    "PublicFlags": ITEM,
    "Recover": (ITEM[1],),
    "Wrapped": ("Left.Origin.get_Fault",),
    "TargetFault": ("Left.Origin.get_Fault",),
    "VirtualBase": ("Left.Gauge.set_Level", "Left.Gauge.get_Level"),
    "VirtualRemote": ("Left.Shift.set_Level", "Left.Shift.get_Level"),
    "VirtualLocal": ("MemberClient.LocalGauge.set_Item", "MemberClient.LocalGauge.get_Item"),
    "VirtualMixed": ("Left.Shift.set_Item", "MemberClient.LocalGauge.set_Item",
                     "Left.Shift.get_Item", "MemberClient.LocalGauge.get_Item"),
    "VirtualLocalFinal": ("MemberClient.LocalFinal.set_Level", "MemberClient.LocalFinal.get_Level"),
    "VirtualHidden": ("Left.Shift.set_Level", "Left.SealedGauge.get_Level",
                      "Left.SealedGauge.set_Level", "Left.Shift.get_Level"),
    "VirtualTwin": ("Left.Shift.set_Level", "Right.Shift.set_Level",
                    "Left.Shift.get_Level", "Right.Shift.get_Level"),
    "AbstractRemote": ("Left.RealGauge.set_Item", "Left.RealGauge.get_Item"),
    "AbstractLocal": ("MemberClient.LocalReal.set_Item", "MemberClient.LocalReal.get_Item"),
}
PROPERTY = "System.Reflection.PropertyInfo::"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(work, log, *args, code=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    result = subprocess.run(args, cwd=work, capture_output=True, env=env, timeout=300,
                            encoding="utf-8", errors="replace")
    text = result.stdout + result.stderr
    (work / log).write_text(text, encoding="utf-8")
    require(result.returncode == code, f"{args} exited {result.returncode}, expected {code}\n{text}")
    return result.stdout.splitlines(), result.stderr.splitlines()


def reference(work):
    run(work, "build.log", "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "-m:1", "--nologo", "-p:NuGetAudit=false")
    build = work / "bin/Oracle/release"
    for name in ("Left", "Right", "MemberClient"):
        shutil.copyfile(build / (name + ".dll"), work / (name + ".dll"))
    rows, details = run(work, "reference.log", "dotnet", "--fx-version", "10.0.14", build / "Oracle.dll")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    (work / "core.txt").write_text("\n".join(details) + "\n", encoding="utf-8")


def declarations(work):
    # The callvirt edges must come from the same loaded CoreLib used by
    # the oracle. Do not accept method names as evidence of IL execution.
    info = (work / "core.txt").read_text(encoding="utf-8").splitlines()
    require(info[0] == "10.0.14", info[0])
    runtime = Path(info[1])
    methods = {}
    for row in info[2:8]:
        match = re.fullmatch(r"(06[0-9A-F]{6}) (System\.Object|Void) (Get|Set)Value\(.*\) "
                             r"[0-9A-F]+ ([0-9A-F]+) ([0-9A-F]*)", row)
        require(match is not None, row)
        token, result, name, sig, body = match.groups()
        require(result == ("Void" if name == "Set" else "System.Object"), row)
        methods[name + str(bytes.fromhex(sig)[1])] = token, bytes.fromhex(body)
    require(set(methods) == {"Set2", "Set3", "Set6", "Get1", "Get2", "Get5"}, methods)
    wrappers = {}
    for short, inner, service in (("Get1", "Get2", "Get5"), ("Set2", "Set3", "Set6")):
        require(not methods[service][1], "Expected an abstract service")
        wrappers[service] = []
        for src, dst in ((inner, service), (short, inner)):
            token, body = methods[src]
            operand = methods[dst][0]
            require(body[-6] == 0x6f and body[-1] == 0x2a and
                    int.from_bytes(body[-5:-1], "little") == int(operand, 16), src)
            wrappers[src] = [(token, f"IL_{len(body)-6:04X}", operand)] + wrappers[dst]
    rejected = [row.split("\t") for row in info[8:]]
    require([row[1] for row in rejected] == [*EXCEPTIONS, *UNSUPPORTED, *VIRTUAL_EXCEPTIONS], rejected)
    expected = EXCEPTIONS | VIRTUAL_EXCEPTIONS
    for owner, name, *results in rejected:
        require(owner == "AccessorRejections" and len(results) == len(INPUTS), name)
        if name in expected:
            require(results == [expected[name][1]] * len(INPUTS), results)
        else:
            require(all(re.fullmatch("-?[0-9]+", val) for val in results), results)
    rows = (work / "cases.tsv").read_text(encoding="ascii").splitlines()
    require([row.split("\t")[:2] for row in rows] == [["MemberAccessors", name] for name in ENTRIES], rows)
    require(all(len(row.split("\t")) == 7 for row in rows), rows)
    left, wrong = (work / "Left.dll").read_bytes(), (work / "WrongType.dll").read_bytes()
    require([(a, b) for a, b in zip(left, wrong, strict=True) if a != b] == [(8, 14)], "WrongType mutation")
    arity = (work / "WrongArity.dll").read_bytes()
    changed = [i for i, (a, b) in enumerate(zip(left, arity, strict=True)) if a != b]
    require(changed and changed[-1] - changed[0] <= 1, "WrongArity must affect just the signature index")
    return runtime, methods, wrappers, dict(zip(ENTRIES, rows, strict=True))


def raw_stream(path, accepted, rejected, wrappers):
    raw = []
    entries = set()
    records = {key: [] for key in (*accepted, *rejected)}
    previous = None
    for row in path.read_text(encoding="ascii").splitlines():
        caller, il, op, target, entry, token = row.split("\t")
        if int(op, 16) > 0xffff:
            require(path.name.endswith("-audit.raw.tsv") and previous == (caller, il, entry, token),
                    f"Unpaired audit marker {row}")
            previous = None
            continue
        previous = (caller, il, entry, token) if target.startswith("0A") else None
        key = entry.split("::")[1]
        require(key in records and token.startswith("06"), row)
        entries.add(key)
        if caller.startswith(PROPERTY):
            require(op == "6F" and target.startswith("06"), row)
            records[key].append((token, il, target))
        raw.append(row)
    require(set(accepted) <= entries, entries)
    for name in accepted:
        expected = [edge for shape in SHAPES.get(name, ()) for edge in wrappers[shape]]
        require(records[name] == expected * len(INPUTS), f"Wrong managed wrapper edges for {name}")
    return raw


def audit_stream(path, accepted, rejected, methods, images):
    targets = {name: [] for name in (*accepted, *rejected)}
    services = {name: [] for name in targets}
    ids = {}
    core_entries = {name: [] for name in targets}
    active = []
    faults = Counter()
    raw = []
    for row in path.read_text(encoding="ascii").splitlines():
        entry, source, caller, il, operand, target, token, method, phase = row.split("\t")
        key = entry.split("::")[1]
        source, target = images[source.lower()], images[target.lower()]
        require(key in targets and caller.startswith("06") and token.startswith("06"), row)
        if phase == "service":
            require(target == "CoreLib" and method.startswith(PROPERTY), row)
            services[key].append(token)
            if source == "MemberClient":
                core_entries[key].append(token)
            else:
                require(source == "CoreLib" and operand == token, row)
        elif phase == "enter":
            active.append(row.rsplit("\t", 1)[0])
            if target == "CoreLib" and source == "MemberClient":
                require(method.startswith(PROPERTY) and operand.startswith("0A"), row)
                core_entries[key].append(token)
            if target in ("Left", "Right", "MemberClient") and ("::get_" in method or "::set_" in method):
                label = target + "." + method.removeprefix("Distant.").replace("::", ".")
                targets[key].append(label)
                require(ids.setdefault(label, token) == token and source == "MemberClient", row)
                require(il.startswith("IL_") and operand.startswith("0A"), row)
        elif phase in ("return", "unwind"):
            require(active and active.pop() == row.rsplit("\t", 1)[0], row)
        elif phase == "throw":
            require(key in ("Wrapped", "TargetFault") and source == target == "Left" and
                    caller == token and method == "Distant.Origin::get_Fault" and
                    il == "IL_0008" and operand == "00000000", row)
            require(active and active[-1].endswith(f"\t{token}\t{method}"), row)
            faults[key] += 1
        else:
            raise ValueError(row)
        raw.append(row)
    require(not active, active)
    require(faults == Counter({key: len(INPUTS) for key in ("Wrapped", "TargetFault") if key in targets}), faults)
    for key in targets:
        wanted = TARGETS.get(key, ()) if key in accepted or key == "TargetFault" else ()
        require(targets[key] == list(wanted) * len(INPUTS), f"{key} accessor calls {targets[key]}")
        if key in accepted:
            entries = [methods[shape][0] for shape in SHAPES.get(key, ())]
            require(core_entries[key] == entries * len(INPUTS), f"{key} wrapper entry points {core_entries[key]}")
            expected = [methods["Set6" if shape.startswith("Set") else "Get5"][0]
                        for shape in SHAPES.get(key, ())]
            require(services[key] == expected * len(INPUTS), f"{key} service calls {services[key]}")
    if "SameTokens" in accepted:
        for method in ("Branch.get_Item", "Branch.set_Item"):
            require(ids["Left." + method] == ids["Right." + method], method)
    if "VirtualTwin" in accepted:
        for method in ("Shift.get_Level", "Shift.set_Level"):
            require(ids["Left." + method] == ids["Right." + method], method)
    return raw


def exercise(work, hosts, declarations, mode):
    runtime, methods, wrappers, table = declarations
    left = {"bad": "WrongType", "arity": "WrongArity"}.get(mode, "Left")
    user = [work / (left + ".dll"), work / "Right.dll"]
    libs = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll"]
    load = user if mode == "missing" else libs + user
    if mode == "reverse":
        load = list(reversed(load))
    images = {digest(file): label for file, label in
              zip([*libs, *user, work / "MemberClient.dll"],
                  ("Runtime", "CoreLib", "Left", "Right", "MemberClient"), strict=True)}
    accepted = ENTRIES
    rejected = {}
    if mode == "invalid":
        accepted = ("Indexed", "Hidden", "VirtualMixed", "AbstractLocal")
        rejected = {name: (6, *value) for name, value in EXCEPTIONS.items()}
        rejected.update({name: (5, *value) for name, value in UNSUPPORTED.items()})
        rejected.update({name: (6, *value) for name, value in VIRTUAL_EXCEPTIONS.items()})
    elif mode == "bad":
        accepted = ("Indexed", "Simple")
        rejected = {"Pair": (5, "0041", "unsupported imported property signature")}
    elif mode == "arity":
        accepted = ("Indexed", "Simple")
        rejected = {"Pair": (3, "0041", "property and accessor signatures disagree")}
    elif mode == "missing":
        accepted = ("Direct", "Inspect")
        rejected = {"Indexed": (5, "0034", "unbound external method")}
    rows = {key: (table[key] if key in table else "AccessorRejections\t" + key + "\t0" * len(INPUTS))
            for key in (*rejected, *accepted)}
    cases = work / (mode + ".tsv")
    cases.write_text("\n".join(rows.values()) + "\n", encoding="ascii")
    expected = [f"PASS MemberAccessors::{name} {len(INPUTS)}" for name in accepted]
    errors = sum(code == 6 for code, _, _ in rejected.values()) * len(INPUTS)
    expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows) * len(INPUTS)} exceptions={errors}")
    traces = {}
    for kind, host in hosts.items():
        prefix = mode + "-" + kind
        raw = work / (prefix + ".raw.tsv")
        linked = work / (prefix + ".linked.tsv")
        extra = [] if kind == "plain" else [raw.name] if kind == "trace" else [raw.name, linked.name]
        args = [arg for lib in load for arg in ("--load", lib)]
        lines, diagnostics = run(work, prefix + ".log", host, *args, "MemberClient.dll", cases.name,
                                 *extra, code=int(bool(rejected)))
        require(lines == expected, f"{prefix} {lines}\n{diagnostics}")
        require(len(diagnostics) == 2 * len(rejected) * len(INPUTS), diagnostics)
        for pos, (key, (code, offset, reason)) in enumerate(rejected.items()):
            cls, _, *values = rows[key].split("\t")
            for j, (original, value) in enumerate(zip(INPUTS, values, strict=True)):
                location = 2 * (pos * len(INPUTS) + j)
                sentinel = 2147483647 if int(value) == -2147483648 else -2147483648
                label = f"{cls}::{key} input={original} expected={value} actual={sentinel} status={code}"
                suffix = f" IL_{offset}: {reason} [MemberClient.dll!{cls}.{key}]"
                require(diagnostics[location] == label and diagnostics[location + 1].endswith(suffix),
                        diagnostics[location:location + 2])
        if kind != "plain":
            traces[kind] = raw_stream(raw, accepted, rejected, wrappers)
        if kind == "audit":
            traces["linked"] = audit_stream(linked, accepted, rejected, methods, images)
            require(traces["trace"] == traces[kind], prefix + " trace drift")
    return traces


def check(work, hosts):
    data = declarations(work)
    forward = exercise(work, hosts, data, "forward")
    require(forward == exercise(work, hosts, data, "reverse"), "Registration order affected the trace")
    for mode in ("invalid", "bad", "arity", "missing"):
        exercise(work, hosts, data, mode)
    print(f"{len(hosts)} hosts each passed {len(INPUTS) * len(ENTRIES) * 2} comparisons, "
          f"{len(INPUTS) * (len(EXCEPTIONS) + len(VIRTUAL_EXCEPTIONS))} exception comparisons, "
          f"{len(INPUTS) * (len(UNSUPPORTED) + 3)} rejections and {len(INPUTS) * 10} recoveries")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    hosts = {"plain": args.plain.resolve(), "trace": args.native.resolve()}
    if args.audit:
        hosts["audit"] = args.audit.resolve()
    if args.output:
        output = args.output.resolve()
        output.mkdir(parents=True, exist_ok=False)
        reference(output)
        check(output, hosts)
    else:
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp)
            reference(output)
            check(output, hosts)
