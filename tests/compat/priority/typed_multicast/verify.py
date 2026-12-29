"""Compare typed invocation list execution and imported delegate identity against .NET 10."""

from collections import Counter
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FX, SDK = "10.0.14", "10.0.403"
INPUTS = (0, 1, -1, -2147483648, 2147483647)


def check(value, why):
    if not value:
        raise AssertionError(why)


def reference(work, cases):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / FX
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libraries = ("System.Runtime", "System.Console", "System.Reflection", "System.Reflection.Metadata",
                 "System.Collections.Immutable", "System.Runtime.Extensions", "System.Memory", "System.IO.FileSystem")
    csc = [dotnet, dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll", "-nologo",
           "-noconfig", "-nostdlib+", "-langversion:14", "-deterministic+", "-optimize+", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libraries)]

    def compile_image(name, source, *links):
        target = "exe" if name == "Inspect" else "library"
        subprocess.run([*csc, f"-target:{target}", f"-out:{name}.dll", *links, cases / source],
                       cwd=work, check=True, timeout=180)

    for name in ("East", "West"):
        compile_image(name, "Targets.cs", f"-define:{name.upper()}")
    compile_image("Inspect", "Probe.cs", "-r:East.dll", "-r:West=West.dll", cases / "Oracle.cs")
    for mode in ("mismatch", "ordinary"):
        (work / mode).mkdir()
        compile_image(mode + "/East", "Targets.cs", "-define:EAST," + mode.upper())
    runtime = {"tfm": "net10.0", "rollForward": "Disable",
               "framework": {"name": "Microsoft.NETCore.App", "version": FX}}
    (work / "Inspect.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": runtime}), encoding="ascii")
    oracle = subprocess.run([dotnet, "Inspect.dll"], cwd=work, text=True,
                            capture_output=True, timeout=180)
    check(oracle.returncode == 0, oracle.stdout + oracle.stderr)
    check(not oracle.stderr, oracle.stderr)
    return fx, oracle.stdout.splitlines()


CORE = "System.Private.CoreLib"
CURSOR = "System.Delegate+InvocationListEnumerator`1::"
FACTORY = "System.Delegate::EnumerateInvocationList"
MOVE, CURRENT, COPY = (CURSOR + s for s in ("MoveNext", "get_Current", "GetEnumerator"))
CTOR = CURSOR + ".ctor"
GET = "System.MulticastDelegate::TryGetAt"
EQUAL = "System.Delegate::op_Equality"
AS = "System.Runtime.CompilerServices.Unsafe::As"
MAIL = "Projects.Mailbox`1::"
ROOTS = (FACTORY, MOVE, CURRENT, COPY)
EACH = [FACTORY, COPY, MOVE, CURRENT, MOVE, CURRENT, MOVE]
CURSORS = {
    "Each": EACH,
    "Snapshot": [FACTORY, CURRENT, MOVE, CURRENT, COPY, MOVE, CURRENT, CURRENT,
                 MOVE, CURRENT, MOVE, CURRENT, MOVE, MOVE, CURRENT, CURRENT],
    "Single": [FACTORY, MOVE, CURRENT, CURRENT, MOVE, CURRENT],
    "Empty": [FACTORY, MOVE, CURRENT, MOVE],
    "Reduced": [FACTORY, COPY, MOVE, CURRENT, MOVE, CURRENT, MOVE, CURRENT, MOVE],
    "OnlyRoot": [FACTORY, MOVE, CURRENT, MOVE, CURRENT, MOVE],
    "Resume": [FACTORY, MOVE, CURRENT, CURRENT, MOVE, CURRENT],
    "WestList": [FACTORY, MOVE, CURRENT, MOVE, CURRENT, CURRENT],
    "RuntimeList": EACH,
    "Embedded": [FACTORY, MOVE, CURRENT],
}
# Target order is part of the assertion. Divide must throw and unwind at
# the original IL site. The skipped Write in Interrupt belongs to West.
TARGETS = {
    "Combine": "East.Apply West.Apply",
    "Remove": "East.Read East.Read East.Read",
    "Each": "East.Apply West.Apply",
    "Snapshot": "East.Apply",
    "Single": "East.Read",
    "Empty": "",
    "Interrupt": "East.Write East.Divide East.Read West.Read",
    "Dynamic": "East.Divide East.Read East.Write",
    "Untyped": "East.Read",
    "Reduced": "East.Read East.Read West.Read",
    "OnlyRoot": "East.Read West.Read",
    "Resume": "East.Divide West.Read",
    "WestList": "West.Read",
    "RuntimeList": "East.Apply East.Read",
    "Embedded": "East.Read",
    "Distinct": "East.Read",
    "Recover": "",
}
COLLECTIONS = {"Combine": 1, "Each": 2, "Snapshot": 1, "Interrupt": 2, "Dynamic": 1,
               "Reduced": 3, "OnlyRoot": 3, "Resume": 1, "Embedded": 1}


def parse(rows):
    reference, methods, collect, factories, specs = {}, {}, {}, {}, set()
    opaque = []
    for line in rows:
        row = line.split("\t")
        if row[0] == "Probe":
            check(row[1] not in reference and len(row) == len(INPUTS) + 2, line)
            reference[row[1]] = line
        elif row[0] == "#":
            _, assembly, name, token, body = row
            check((assembly, name) not in methods and token.startswith("06") and body, line)
            methods[assembly, name] = token, bytes.fromhex(body)
        elif row[0] == "~":
            collect[row[1]] = f"{int(row[2]):08X}"
        elif row[0] == "T":
            specs.add(row[1])
        else:
            check(row[0] == "@", line)
            _, token, name, assembly, family, shape = row
            check(token.startswith("2B") and shape.startswith("0A011512") and shape.endswith("020808"), row)
            if family == "Opaque`2":
                opaque.append(shape[4:])
            if name == "EnumerateInvocationList":
                check((assembly, family) not in factories, row)
                factories[assembly, family] = token
    check(len(opaque) == 2 and opaque[0] == opaque[1] and opaque[0] not in specs, opaque)
    check(set(factories) == {("East", "Route`2"), ("West", "Route`2"),
                             ("East", "Opaque`2"), ("System.Runtime", "Func`2")}, factories)
    check(set(collect) == {"Inspect", "East", "West"} and set(reference) == set(TARGETS), rows)
    for method in ("Read", "Write", "Apply", "Divide"):
        check(methods["East", MAIL + method][0] == methods["West", MAIL + method][0], method)
    return reference, methods, collect, factories


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def operand(body, offset, opcodes):
    check(body[offset] in opcodes and offset + 5 <= len(body), (offset, body.hex()))
    return f"{int.from_bytes(body[offset + 1:offset + 5], 'little'):08X}"


def audit_rows(work, fx, managed, dispatch, methods, collect, factories, passed, images):
    hashes = {Path(path).stem: digest(work / path) for path in images}
    hashes["Inspect"] = digest(work / "Inspect.dll")
    hashes[CORE] = digest(fx / (CORE + ".dll"))
    by_hash = {v: k for k, v in hashes.items()}
    check(len(hashes) == len(by_hash), hashes)
    cursors, targets, roots, calls, collections = [], [], [], [], Counter()
    for line in managed.read_text().splitlines():
        probe, caller, token, site, member, target, actual, method, event = line.split("\t")
        name = probe.removeprefix("Probe::")
        check(name in passed, line)
        caller_name = by_hash[caller]
        owner = by_hash[target]
        if method.startswith(MAIL):
            check(owner in ("East", "West") and actual == methods[owner, method][0], line)
            if method == MAIL + ".ctor":
                continue
            targets.append((name, owner, method, event))
            if event == "throw":
                check(caller == target and actual == token and member == "00000000" and
                      methods[owner, method][1][int(site[3:], 16)] == 0x5b, line)
            else:
                source, body = methods["Inspect", probe]
                check(caller_name == "Inspect" and source == token and
                      operand(body, int(site[3:], 16), (0x28, 0x6f)) == member, line)
            continue
        if method in ROOTS:
            source = probe
            check(caller_name == "Inspect" and name in CURSORS, line)
            if method == FACTORY:
                key = {"WestList": ("West", "Route`2"), "Embedded": ("East", "Opaque`2"),
                       "RuntimeList": ("System.Runtime", "Func`2")}.get(name, ("East", "Route`2"))
                check(factories[key] == member, line)
            else:
                check(member.startswith("0A"), line)
            if event == "enter":
                roots.append((name, site, method, actual, token))
        elif caller_name == CORE and token in (methods[CORE, FACTORY][0], methods[CORE, MOVE][0]):
            source = FACTORY if token == methods[CORE, FACTORY][0] else MOVE
        else:
            continue
        check(owner == CORE and methods[CORE, method][0] == actual, line)
        expected, body = methods[caller_name, source]
        check(token == expected and operand(body, int(site[3:], 16), (0x73 if method == CTOR else 0x28,)) == member,
              line)
        cursors.append((name, method, event))

    for line in dispatch.read_text().splitlines():
        caller, site, op, token, probe, source = line.split("\t")
        name = probe.removeprefix("Probe::")
        check(name in passed, line)
        if caller in ROOTS and op == "20000":
            calls.append((name, site, caller, token, source))
        if caller == probe and name in CURSORS:
            # A closed iterator must not use the pre-existing untyped dispatch.
            check(op not in ("10091", "10092"), line)
        if op == "28" and caller in (probe, MAIL + "Write"):
            assembly = "Inspect" if caller == probe else "East"
            if token == collect[assembly]:
                actual, body = methods[assembly, caller]
                check(actual == source and operand(body, int(site[3:], 16), (0x28,)) == token, line)
                collections[name] += 1

    expected_cursors, expected_targets = [], []
    for name in passed:
        for _ in INPUTS:
            for method in CURSORS.get(name, []):
                expected_cursors.append((name, method, "enter"))
                nested = []
                if method == FACTORY:
                    nested = [AS, CTOR]
                if method == MOVE:
                    nested = ([GET] if name != "Empty" else []) + [AS, EQUAL]
                for child in nested:
                    for event in (["service"] if child == AS else ["enter", "return"]):
                        expected_cursors.append((name, child, event))
                expected_cursors.append((name, method, "return"))
            for item in TARGETS[name].split():
                assembly, method = item.split(".")
                events = ["enter", "throw", "unwind"] if method == "Divide" else ["enter", "return"]
                expected_targets.extend((name, assembly, MAIL + method, event) for event in events)
    check(calls == roots, ("linked calls", calls[:8], roots[:8]))
    check(cursors == expected_cursors, ("cursor events", len(cursors), len(expected_cursors)))
    check(targets == expected_targets, ("target events", len(targets), len(expected_targets)))
    check(collections == Counter({name: COLLECTIONS.get(name, 0) * len(INPUTS) for name in passed}), collections)


def verify(work, fx, reference, methods, collect, factories, host, audit):
    for case in ("normal", "reverse", "missing", "ordinary", "mismatch", "nocore", "runtime"):
        failures = {}
        names = list(TARGETS)
        images = ["East.dll", "West.dll"]
        framework = [fx / "System.Runtime.dll", fx / (CORE + ".dll")]
        locals_failure = (5, "0000", "unsupported method, sections or locals")
        if case == "reverse":
            images.reverse()
            names.reverse()
        elif case == "missing":
            images.remove("West.dll")
            names = ["Each", "WestList", "Single", "RuntimeList", "Recover"]
            failures = {name: locals_failure for name in names[:2]}
        elif case == "ordinary":
            images[0] = case + "/East.dll"
            names = ["Each", "Single", "Empty", "WestList", "Recover"]
            failures = {name: locals_failure for name in names[:3]}
        elif case == "mismatch":
            images[0] = case + "/East.dll"
            names = ["Each", "Single", "Empty", "WestList", "Recover"]
            # The declaration still closes to int -> int, but Invoke(!0)
            # cannot bind to Invoke(!1). Null enumeration has no Invoke.
            failures = {"Each": (5, "0057", "unsupported constructed receiver"),
                        "Single": (5, "003E", "unsupported constructed receiver")}
        elif case in ("nocore", "runtime"):
            del framework[1 if case == "nocore" else 0]
            names = ["Each", "Empty", "RuntimeList", "Recover"]
            failures = {name: (5, offset, "assembly: missing identity")
                        for name, offset in zip(names[:3], ["0032", "0001", "0030"], strict=True)}
        dependencies = [*images, *framework]
        load = [item for image in dependencies for item in ("--load", image)]
        sample = work / (case + ".tsv")
        sample.write_text("".join(reference[name] + "\n" for name in names), encoding="ascii")
        managed = work / (case + ".managed.tsv")
        extra = [case + ".dispatch.tsv", managed] if audit else []
        proc = subprocess.run([host, *load, "Inspect.dll", sample, *extra],
                              cwd=work, text=True, capture_output=True, timeout=240)
        count = len(names)
        summary = f"NovaCLR priority methods={count} rows={count * len(INPUTS)} exceptions=0"
        passed = [name for name in names if name not in failures]
        check(proc.returncode == int(bool(failures)), f"{case} {proc.returncode} {proc.stderr}")
        check(proc.stdout.splitlines() == [f"PASS Probe::{name} {len(INPUTS)}" for name in passed] + [summary],
              proc.stdout)
        errors = iter(proc.stderr.splitlines())
        for name, (status, offset, reason) in failures.items():
            for x, value in zip(INPUTS, reference[name].split("\t")[2:], strict=True):
                sentinel = 2147483647 if int(value) == -2147483648 else -2147483648
                expected = f"Probe::{name} input={x} expected={value} actual={sentinel} status={status}"
                message = f" IL_{offset}: {reason} [Inspect.dll!Probe.{name}]"
                token = int(methods["Inspect", "Probe::" + name][0], 16)
                check(next(errors, "") == expected and
                      next(errors, "") == f"  invoke: 0x{token:08X}" + message, proc.stderr)
        check(next(errors, None) is None, proc.stderr)
        if audit:
            dispatch = work / (case + ".dispatch.tsv")
            audit_rows(work, fx, managed, dispatch, methods, collect, factories, passed, images)
        print(host.name, case, f"passed={len(passed) * len(INPUTS)} rejected={(count - len(passed)) * len(INPUTS)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="typed-multicast-") as directory:
        folder = Path(directory)
        runtime, lines = reference(folder, args.cases.resolve(strict=True))
        parsed = parse(lines)
        verify(folder, runtime, *parsed, args.plain.resolve(strict=True), False)
        verify(folder, runtime, *parsed, args.audit.resolve(strict=True), True)
