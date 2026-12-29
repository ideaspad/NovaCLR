"""Exercise Intern/IsInterned through CoreLib's managed wrappers and QCalls on Windows x64."""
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
from string_char_edges import patch
from sum_il import PATCH, SDK, check_files

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from joint_pe import Image
sys.path.pop(0)

NAME = "StringPool"
# I and Q are successful calls. Lowercase marks a managed null exception.
PROGRAM = {"Miss": "Q", "Publish": "I", "Lookup": "Q", "Repeat": "IIQ", "Collect": "IQI",
           "Literal": "QI", "NullIntern": "i", "NullQuery": "q", "Recover": "iIQ"}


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
    require(len(oracle) == len(PROGRAM) and all(r[0] == "Entry" and len(r) == 7 for r in oracle), "oracle")
    tests = {r[1]: list(map(int, r[2:])) for r in oracle}
    require(list(tests) == list(PROGRAM), "missing methods")
    return dll, tests


ROOTS = {"I": "06000968", "Q": "0600096A"}
SERVICES = {"I": "06000967", "Q": "06000969"}
GUARD, THROW, ERROR_CTOR = "06000C99", "06000C9D", "06000C95"
HANDLE, POINTER, SPEC = "060083B4", "0600835F", "2B00121C"
EQUAL, EQUALS = "06000989", "06000987"


def physical_sites(app, core):
    for key, name in (("I", "Intern"), ("Q", "IsInterned")):
        wrapper, service = core.method(ROOTS[key]), core.method(SERVICES[key])
        symbol = "System.String::" + name
        require(wrapper.full_name == service.full_name == symbol and wrapper.ordinary_il() and
                wrapper.signature.hex() == "00010e0e" and service.signature.hex() == "000101119ef8" and
                service.flags == 0x2091 and service.impl == 0x80 and not service.rva, symbol)
        imports = []
        for i in range(1, core.counts[28] + 1):
            flags, member, entry, library = core.row(28, i)
            if member == (int(SERVICES[key][2:], 16) << 1) | 1:
                imports.append((flags, core.string(entry), core.string(core.row(26, library)[0])))
        require(imports == [(0x101, "String_" + name, "QCall")], symbol + " ImplMap")
    handle = core.method(HANDLE)
    require(handle.full_name == "System.Runtime.CompilerServices.StringHandleOnStack::.ctor" and
            handle.signature.hex() == "200101100e" and handle.ordinary_il() and handle.code[7] == 0x7d, HANDLE)
    field = int.from_bytes(handle.code[8:12], "little")
    flags, name, signature = core.row(4, field & 0xffffff)
    require(field >> 24 == 4 and flags == 1 and core.string(name) == "_ptr" and
            core.blob(signature).hex() == "060f01", "handle field")
    require(core.reference(SPEC) == ("AsPointer", "1001010f01101e00", "0a010e") and
            core.row(43, int(SPEC[2:], 16))[0] == int(POINTER[2:], 16) << 1 and
            core.method(POINTER).full_name == "System.Runtime.CompilerServices.Unsafe::AsPointer", SPEC)

    # Pick actual MemberRefs and verify the statically encoded call order.
    methods = {}
    for i in range(1, app.counts[6] + 1):
        caller = f"06{i:06X}"
        method = app.method(caller)
        if method.owner == "Entry" and method.name in (*PROGRAM, "Error"):
            require(method.name not in methods and method.ordinary_il(), method.name)
            methods[method.name] = caller
    refs = {}
    for rid in range(1, app.counts[10] + 1):
        member = f"0A{rid:06X}"
        for token in (*ROOTS.values(), EQUAL):
            target = core.method(token)
            if app.reference(member) != (target.name, target.signature.hex(), ""):
                continue
            owner = app.row(10, rid)[0]
            scope, type_name, ns = app.row(1, owner >> 3)
            assembly = app.row(35, scope >> 2)
            require(owner & 7 == 1 and scope & 3 == 2 and app.string(ns) == "System" and
                    app.string(type_name) == "String" and app.string(assembly[6]) == "System.Runtime" and
                    assembly[:4] == (10, 0, 0, 0), member)
            refs[member] = token
    sites = {}
    for name, pattern in (*PROGRAM.items(), ("Error", "=")):
        caller = methods[name]
        code = app.method(caller).code
        calls = []
        for pos, opcode in enumerate(code):
            if opcode != 0x28 or pos + 5 > len(code):
                continue
            member = f"{int.from_bytes(code[pos + 1:pos + 5], 'little'):08X}"
            if member in refs:
                il = f"IL_{pos:04X}"
                app.site(caller, il, member)
                calls.append((caller, il, member, refs[member]))
        require([s[-1] for s in calls] == [EQUAL if c == "=" else ROOTS[c.upper()] for c in pattern], name)
        sites[name] = calls
    return sites


def check_traces(app, core, sites, dispatch, events, legacy):
    expected, routed = [], []

    def record(site, event, source=CORE):
        caller, il, member, token = site
        method = core.method(token)
        if event == "enter":
            require(method.ordinary_il(), site)
        if event == "throw":
            require(caller == token == THROW and method.code[6] == 0x7a and il == "IL_0006", site)
        elif source == CORE:
            code, ref = core.site(caller, il, member)
            require(ref[:2] == (method.name, method.signature.hex()) and
                    code[:2] == ("73" if token in (HANDLE, ERROR_CTOR) else "28") and
                    (member == token or (member, token) == (SPEC, POINTER)), site)
        expected.append([entry, source, caller, il, member, CORE, token, method.full_name, event])

    for name, pattern in PROGRAM.items():
        entry = "Entry::" + name
        for _ in INPUTS:
            for call, site in zip(pattern, sites[name], strict=True):
                caller, il, member, token = site
                routed.append([entry, il, "28", member, entry, caller])
                if legacy:
                    raw = "10063" if call.upper() == "I" else "10064"
                    routed.append([entry, il, raw, "00000000", entry, caller])
                else:
                    status = "20001" if call.islower() else "20000"
                    routed.append([core.method(token).full_name, il, status, token, entry, caller])
                    record(site, "enter", app.sha)
                    guard = (token, "IL_0006", GUARD, GUARD)
                    record(guard, "enter")
                    if call.islower():
                        throw = (GUARD, "IL_0004", THROW, THROW)
                        record(throw, "enter")
                        record((THROW, "IL_0001", ERROR_CTOR, ERROR_CTOR), "service")
                        record((THROW, "IL_0006", "00000000", THROW), "throw")
                        record(throw, "unwind")
                        record(guard, "unwind")
                        record(site, "unwind", app.sha)
                    else:
                        record(guard, "return")
                        ctor = (token, "IL_000D", HANDLE, HANDLE)
                        record(ctor, "enter")
                        record((HANDLE, "IL_0002", SPEC, POINTER), "service")
                        record(ctor, "return")
                        service = SERVICES[call]
                        record((token, "IL_0012", service, service), "service")
                        record(site, "return", app.sha)
                if call.islower():
                    # The catch block validates ParamName with String.op_Equality.
                    check = sites["Error"][0]
                    record(check, "enter", app.sha)
                    record((EQUAL, "IL_0002", EQUALS, EQUALS), "enter")
                    record((EQUAL, "IL_0002", EQUALS, EQUALS), "return")
                    record(check, "return", app.sha)
    pairs = {(s[0], s[1]) for name in PROGRAM for s in sites[name]}
    require([r for r in dispatch if (r[5], r[1]) in pairs] == routed, "wrong public dispatch")
    observed = rows(events)
    require(len(observed) == len(expected), ("managed events", len(observed), len(expected)))
    for i, (got, want) in enumerate(zip(observed, expected)):
        require(got == want, (i, got, want))
    print("managed", len(observed), "pool calls", len(routed) // 2,
          dict(Counter(r[6] for r in observed if r[-1] == "service")), flush=True)


def check_rejection(folder, label, dll, tests, sites, actual, trace, managed):
    require(not trace and not rows(managed), label + " dispatched code")
    expected = []
    for name, values in tests.items():
        require([actual[name, x] for x in INPUTS] == answers(name, values, "reject"), (label, name))
        caller, il, *_ = sites[name][0]
        if name == "Miss":
            # The scalar attempt reached the following ldnull before typed binding.
            il, reason = "IL_000D", "unsupported IL opcode"
        else:
            reason = {"absent": "unbound string signature", "core": "unbound string signature",
                      "facade": "assembly: missing identity", "field": "unsupported external value access",
                      "spec": "invalid string pool service", "import": "invalid string pool service"}[label]
        expected.extend([f"  invoke: 0x{caller} {il}: {reason} [{dll.name}!Entry.{name}]"] * len(INPUTS))
    log = (folder / (label + ".priority_plain.log")).read_text(encoding="utf-8").splitlines()
    require([row for row in log if row.startswith("  invoke:")] == expected, label + " diagnostics")


def mutations(out, path, core):
    # Only NovaCLR sees the three modified images. Each retains the same
    # assembly identity, PE layout and public signatures as the reference.
    code = core.method(HANDLE).code
    yield "field", patch(out, "wrong-field", path, code.hex(), 8, 0xfe)
    require(core.reference("2B00121D") == ("AsPointer", "1001010f01101e00", "0a01119f00"), "alternate spec")
    yield "spec", patch(out, "wrong-spec", path, code.hex(), 3, 0x1d)
    raw = path.read_bytes()
    for member in (b"String_Intern\0", b"String_IsInterned\0"):
        require(raw.count(member) == 1, member)
        raw = raw.replace(member, b"X" + member[1:])
    changed = out / "wrong-import" / path.name
    changed.parent.mkdir()
    changed.write_bytes(raw)
    yield "import", changed


def recover(out, executable, dll, images, tests, sites):
    # This driver repeats each input both in a single call and in an overlapping
    # batch, so only select probes that remain valid when the entry is repeated.
    for name in ("Collect", "NullIntern", "NullQuery"):
        caller, il, *_ = sites[name][0]
        result = subprocess.run([executable, dll, *images, dll.name, name, caller, il, *map(str, tests[name])],
                                capture_output=True, timeout=180)
        (out / ("recovery." + name + ".log")).write_bytes(result.stdout + result.stderr)
        require(result.returncode == 0 and not result.stderr and
                result.stdout.splitlines()[-1:] == [b"PASS accepted=12 rejected=36 stale=1"], name + " recovery")
        print("recovery", name, "accepted=12 rejected=36 stale=1", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("StringPool.cs.in"))
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--before", type=Path)
    parser.add_argument("--preferred", type=Path)
    parser.add_argument("--recovery", type=Path)
    options = parser.parse_args()
    out = options.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, RUNTIME)
    images = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll"]
    dll, tests = compile_case(dotnet, out, options.source)
    app = Image(dll, digest(dll))
    core = Image(images[1], CORE)
    try:
        sites = physical_sites(app, core)
        runs = [("registered", options.hosts, images), ("reverse", options.hosts, images[::-1])]
        if options.before:
            runs.append(("before", options.before, images))
        if options.preferred:
            runs.append(("preferred", options.preferred, images))
        for label, hosts, dependencies in runs:
            legacy = label == "before"
            actual, trace, events = invoke(hosts.resolve(), out, label, dependencies, dll, tests)
            differences = 0
            for name, values in tests.items():
                for x, value in zip(INPUTS, values, strict=True):
                    lost_name = legacy and name in ("NullIntern", "NullQuery", "Recover")
                    require(actual[name, x] == (0 if lost_name else value, 0), (label, name, x))
                    differences += actual[name, x] != (value, 0)
            require(differences == (15 if legacy else 0), label + " differences")
            check_traces(app, core, sites, trace, events, legacy)
            if label in ("preferred", "reverse"):
                for suffix in ("results.tsv", "managed.tsv", "dispatch.tsv"):
                    require((out / (label + "." + suffix)).read_bytes() ==
                            (out / ("registered." + suffix)).read_bytes(), label + " " + suffix)
            print(label, "rows", len(actual), "differences", differences, flush=True)

        invalid = [("absent", []), ("facade", images[:1]), ("core", images[1:])]
        invalid.extend((label, [images[0], changed]) for label, changed in mutations(out, images[1], core))
        for label, dependencies in invalid:
            actual, trace, events = invoke(options.hosts.resolve(), out, label, dependencies, dll, tests)
            check_rejection(out, label, dll, tests, sites, actual, trace, events)
            print(label, "rejected", len(actual), flush=True)
        driver = options.recovery or options.hosts / "string_search_recovery.exe"
        recover(out, driver.resolve(), dll, images, tests, sites)
    finally:
        core.close()
        app.close()


if __name__ == "__main__":
    main()
