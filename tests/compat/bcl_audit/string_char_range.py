"""Exercise the four Char + Int32 String search MemberRefs against the Windows x64 .NET 10.0.14 runtime.

Run with --hosts HOSTS --source StringCharRange.cs --out NEW [--before OLD_HOSTS].
--before checks the original registered shortcuts, including the 32 lost parameter names
and three additional range errors moved from the StringPool controls.
--preferred accepts hosts from the IL-first stage. Link string_search_recovery.c
with the new library and pass --recovery if its executable is outside HOSTS.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import shutil
import subprocess
import sys

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from migration import ROOT, require
from scalar_leaf import RUNTIME, rows
from span_order_cases import SERVICES
from string_char_edges import patch
from sum_il import PATCH, SDK, check_files

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from joint_pe import Image
sys.path.pop(0)


NAME = "StringCharRange"
FORWARD, WINDOW, BACKWARD, REVERSE = "06000A61", "06000A64", "06000A6F", "06000A70"
GROUPS = {
    FORWARD: "Forward FromEnd LongForward InvalidStart PoolFrom",
    WINDOW: "Window EmptyWindow Missing Suffix BothInvalid InvalidCount EmptyForward PoolRange",
    BACKWARD: "Backward ToStart LongBackward InvalidReverse PoolLastFrom",
    REVERSE: ("Reverse EmptyReverse MissingReverse Prefix ReverseBothInvalid ReverseCount EmptyBackward "
              "BadReceiver PoolLastRange PoolCount"),
}
ROOTS = {name: token for token, names in GROUPS.items() for name in names.split()}
SERVICES_USED = {"06001F56": "System.SR::GetResourceString", "06000CA0": "System.ArgumentOutOfRangeException::.ctor",
                 **{k: "System.Runtime." + SERVICES[k] for k in
                    ("06008362", "06008363", "06008364", "06008366", "060078A1", "06004F37")}}
THROW = "06002476"


def error_resource(name, x):
    if name == "PoolRange" and x == 1:
        return "06002152"
    if name == "PoolLastRange" and x == 2147483647:
        return "06002151"
    if name == "PoolCount" and x == 0:
        return "0600213E"
    if name == "EmptyForward":
        return "0600213E" if x == 0 else "06002152"
    if name in ("InvalidStart", "BothInvalid"):
        return "06002152"
    if name in ("InvalidReverse", "ReverseBothInvalid") and x:
        return "06002151"
    if name == "InvalidCount" or (name == "ReverseCount" and x):
        return "0600213E"
    return None


def compile_case(dotnet, folder, source):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    cfg = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                              "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (folder / (NAME + ".runtimeconfig.json")).write_text(json.dumps(cfg), encoding="ascii")
    shutil.copyfile(source, folder / (NAME + ".cs"))
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-noconfig",
                    "-optimize+", "-warnaserror+", "-deterministic+", "-out:" + NAME + ".dll",
                    *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], NAME + ".cs"],
                   cwd=folder, check=True, timeout=150)
    dll = folder / (NAME + ".dll")
    with (folder / "oracle.tsv").open("xb") as output:
        subprocess.run([dotnet, dll], cwd=folder, stdout=output, check=True, timeout=90)
    oracle = rows(folder / "oracle.tsv")
    require(len(oracle) == len(ROOTS) and all(r[0] == "Entry" and len(r) == 7 for r in oracle), "oracle")
    tests = {r[1]: list(map(int, r[2:])) for r in oracle}
    require(tests.keys() == ROOTS.keys(), "missing methods")
    return dll, tests


def checked_sites(folder, app, core):
    sites = {}
    for name, caller, il, member, target, op in rows(folder / "sites.tsv"):
        require(name not in sites and ROOTS[name] == target and member.startswith("0A"), name)
        method = core.method(target)
        symbol = "IndexOf" if target in (FORWARD, WINDOW) else "LastIndexOf"
        code, ref = app.site(caller, il, member)
        signature = "2002080308" if target in (FORWARD, BACKWARD) else "200308030808"
        require(app.method(caller).full_name == "Entry::" + name and method.ordinary_il() and
                method.full_name == "System.String::" + symbol and method.signature.hex() == signature and
                ref[:2] == (symbol, signature) and code[:2].upper() == op and op in ("28", "6F"), name)
        sites[name] = caller, il, member, target, op
    require(sites.keys() == ROOTS.keys(), "incomplete C# sites")
    return sites


def check_dispatch(trace, sites, tests, core, legacy):
    # Both raw dispatch records must refer to the same physical MemberRef.
    pairs = {(caller, il) for caller, il, *_ in sites.values()}
    actual = [r for r in trace if (r[5], r[1]) in pairs]
    expected = []
    for name in tests:
        caller, il, member, target, op = sites[name]
        entry = "Entry::" + name
        for x in INPUTS:
            expected.append([entry, il, op, member, entry, caller])
            if name == "BadReceiver":
                continue
            if legacy:
                kind = "10015" if target in (FORWARD, WINDOW) else "1002D"
                expected.append([entry, il, kind, "00000000", entry, caller])
            else:
                kind = "20001" if error_resource(name, x) else "20000"
                expected.append([core.method(target).full_name, il, kind, target, entry, caller])
    require(actual == expected, "unexpected String search dispatch")


def check_path(name, x, event, targets, services, thrown):
    reason = error_resource(name, x)
    reverse = ROOTS[name] in (BACKWARD, REVERSE)
    window = REVERSE if reverse else WINDOW
    require(targets[window] == 1 and targets[ROOTS[name]] == 1, "missing range body")
    empty = (name == "EmptyBackward" or (name == "PoolLastRange" and x == -2147483648) or
             (reverse and x == 0 and not name.startswith("Pool") and name not in ("Prefix", "LongBackward")))
    if reason:
        require(event == "unwind" and thrown == 1, name)
        for token in (THROW, "060024B3", "060024BD", "060024BE", reason):
            require(targets[token] == 1, (name, token))
        require(services == {"06001F56": 1, "06000CA0": 1}, "unexpected argument/lookup services")
    else:
        require(event == "return" and not thrown and not targets[THROW] and
                not services["06000CA0"] and not services["06001F56"], name)
    searched = int(not reason and not empty)
    require(targets["06001ED4"] == (0 if reverse else searched) and
            targets["06001EE9"] == (searched if reverse else 0), (name, x, "SpanHelpers search"))


def check_managed(path, sites, app, core, legacy):
    calls, targets, services = Counter(), Counter(), Counter()
    stack = []
    thrown = 0
    for row in rows(path):
        entry, source, caller, il, member, image, token, symbol, event = row
        method = core.method(token)
        require(image == CORE and method.full_name == symbol, row)
        if event == "throw":
            require(stack and not thrown and (entry, source, caller) == (stack[-1][0], CORE, stack[-1][6]) and
                    token == caller == THROW and il == "IL_0007" and member == "00000000" and
                    method.code[7] == 0x7a, row)
            thrown += 1
            continue
        if event in ("return", "unwind"):
            require(stack and stack.pop() == row[:-1] and (event == "unwind") == bool(thrown), row)
            if not stack and token in GROUPS:
                name = entry.removeprefix("Entry::")
                check_path(name, INPUTS[calls[name]], event, targets, services, thrown)
                calls[name] += 1
            continue
        if not stack:
            thrown = 0
            targets.clear()
            services.clear()
            require(event == "enter" and source == app.sha, row)
            code, ref = app.site(caller, il, member)
            require(ref[:2] == (method.name, method.signature.hex()), row)
            if token in GROUPS:
                name = entry.removeprefix("Entry::")
                require(not legacy and name != "BadReceiver" and calls[name] < len(INPUTS) and
                        sites[name] == (caller, il, member, token, code[:2].upper()), row)
            else:
                # The caller and its exception handler also read Length and Chars.
                require(token in ("060009E1", "060009E2"), row)
        else:
            require(not thrown and (entry, source, caller) == (stack[-1][0], CORE, stack[-1][6]), row)
            _, ref = core.site(caller, il, member)
            require(method.name == ref[0] or method.name.endswith("." + ref[0]), row)
            if member.startswith("06"):
                require(token == member, row)
            if event == "service":
                require(SERVICES_USED.get(token) == symbol, row)
                services[token] += 1
                continue
        require(event == "enter" and token not in SERVICES_USED and method.ordinary_il(), row)
        targets[token] += 1
        stack.append(row[:-1])
    expected = {} if legacy else {name: len(INPUTS) for name in sites if name != "BadReceiver"}
    require(not stack and calls == expected, ("incomplete managed roots", calls))


def rejection_sites(folder, app, sites):
    # With only the facade loaded, the first Length MemberRef can fail
    # before the intended search. Identify it from the admitted IL trace.
    prior = {}
    for entry, source, caller, il, member, image, target, _, event in rows(folder / "registered.managed.tsv"):
        name = entry.removeprefix("Entry::")
        method, position, *_ = sites[name]
        if (event == "enter" and source == app.sha and caller == method and target == "060009E2" and
                int(il[3:], 16) < int(position[3:], 16)):
            code, ref = app.site(caller, il, member)
            require(image == CORE and code[:2] == "6f" and ref[:2] == ("get_Length", "200008"), (name, il))
            prior.setdefault(name, il)
    require(set(prior) == {"FromEnd", "Reverse", "EmptyWindow", "Missing", "MissingReverse", "Suffix"},
            "changed early Length calls")
    return prior


def check_rejection(folder, label, dll, tests, sites, prior):
    expected = []
    for name in tests:
        method, position, *_ = sites[name]
        # A tie with the scalar verifier retains its earlier diagnostic.
        tied = name in ("Forward", "Backward", "ToStart", "Window", "EmptyReverse")
        if label == "facade" and name in prior:
            position = prior[name]
            tied = name != "Suffix"
        reason = "unsupported IL opcode" if tied else {
            "absent": "unbound string signature", "core": "unbound string signature",
            "facade": "assembly: missing identity", "wrong": "invalid String comparison definition",
        }[label]
        message = f"  invoke: 0x{method} {position}: {reason} [{dll.name}!Entry.{name}]"
        expected.extend([message] * len(INPUTS))
    log = (folder / (label + ".priority_plain.log")).read_text(encoding="utf-8")
    require([line for line in log.splitlines() if line.startswith("  invoke:")] == expected,
            label + " different diagnostic identity")


def check_recovery(folder, executable, dll, images, tests, sites):
    # Resolve once before either dependency is loaded. The existing C11
    # driver checks duplicate registration, old handles and overlapping batches.
    selected = ("LongForward", "LongBackward", "Prefix", "EmptyForward", "EmptyBackward", "BadReceiver",
                "InvalidStart", "InvalidReverse", "InvalidCount", "ReverseCount")
    require({sites[name][3] for name in selected} == GROUPS.keys(), "recovery coverage")
    for name in selected:
        method, position, *_ = sites[name]
        result = subprocess.run([executable, dll, *images, dll.name, name, method, position, *map(str, tests[name])],
                                capture_output=True, timeout=180)
        (folder / ("recovery." + name + ".log")).write_bytes(result.stdout + result.stderr)
        require(result.returncode == 0 and not result.stderr and
                result.stdout.splitlines()[-1:] == [b"PASS accepted=12 rejected=36 stale=1"], name + " recovery")
    print("same handles recovered", len(selected), "entries in both orders")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("StringCharRange.cs.in"))
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--before", type=Path)
    parser.add_argument("--preferred", type=Path)
    parser.add_argument("--recovery", type=Path)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, RUNTIME)
    images = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll"]
    dll, tests = compile_case(dotnet, out, args.source)
    app = Image(dll, digest(dll))
    core = Image(images[1], CORE)
    try:
        sites = checked_sites(out, app, core)
        cases = [("registered", args.hosts, images), ("reverse", args.hosts, images[::-1])]
        if args.before:
            cases.append(("before", args.before, images))
        if args.preferred:
            cases.append(("preferred", args.preferred, images))
        for label, hosts, dependencies in cases:
            legacy = label == "before"
            observed, trace, events = invoke(hosts.resolve(), out, label, dependencies, dll, tests)
            differences = Counter()
            for name, values in tests.items():
                for x, value in zip(INPUTS, values):
                    missing = legacy and error_resource(name, x)
                    require(observed[name, x] == (0 if missing else value, 0), (label, name, x))
                    if observed[name, x] != (value, 0):
                        differences["pool" if name.startswith("Pool") else "original"] += 1
            require(differences == ({"original": 32, "pool": 3} if legacy else {}), label + " difference count")
            check_dispatch(trace, sites, tests, core, legacy)
            check_managed(events, sites, app, core, legacy)
            if label in ("preferred", "reverse"):
                for ext in ("results.tsv", "managed.tsv", "dispatch.tsv"):
                    require((out / (label + "." + ext)).read_bytes() == (out / ("registered." + ext)).read_bytes(),
                            label + " changed " + ext)
            print(label, "rows", len(observed), "differences", sum(differences.values()), flush=True)
        prior = rejection_sites(out, app, sites)
        # Change one ldc.i4 operand in the range check without breaking PE layout.
        changed = patch(out, "changed", images[1], core.method(WINDOW).code.hex(), 9, 0x17)
        for label, dependencies in (("absent", []), ("facade", images[:1]), ("core", images[1:]),
                                    ("wrong", [images[0], changed])):
            observed, trace, events = invoke(args.hosts.resolve(), out, label, dependencies, dll, tests)
            for name, values in tests.items():
                require([observed[name, x] for x in INPUTS] == answers(name, values, "reject"), (label, name))
            require(not trace and not rows(events), label + " executed code")
            check_rejection(out, label, dll, tests, sites, prior)
            print(label, "rejected", len(observed), flush=True)
        driver = args.recovery or args.hosts / "string_search_recovery.exe"
        check_recovery(out, driver.resolve(), dll, images, tests, sites)
    finally:
        core.close()
        app.close()


if __name__ == "__main__":
    main()
