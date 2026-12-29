"""Verify nonvirtual MethodSpec addresses on imported generic instance receivers."""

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

# For each entry list the exact method groups, factory arguments and
# invoked bodies in order. Unqualified addresses use East.Mailbox<int>.
# "s" and "i" denote String and Int32 in the original PE.
CASES = {
    "Direct": ("Read<i>", "", "Read"),
    "Bound": ("Read<s>", "route", "Read"),
    "Dynamic": ("ThroughGC<i>", "hidden", "ThroughGC"),
    "Distinct": ("Read<i> Read<s>", "route route", "Read"),
    "WrongOwner": ("Echo<i> Text.Echo<i>", "route route", "Echo"),
    "WrongImage": ("Read<i> West.Read<i>", "west west route", "Read West.Read"),
    "WrongSignature": ("Read<s>", "mixed route", "Read"),
    "Mixed": ("Return<s>", "mixed", "Return"),
    "Multi": ("First<is> First<si>", "route route", "First"),
    "Join": ("Both<si>", "join", "Both"),
    "Nested": ("Forward<s>", "route", "Forward"),
    "Literal": ("Text.Adjust<i> WestText.Adjust<i>", "route route", "Adjust West.Adjust"),
    "Multicast": ("Update<s> ThroughGC<s>", "", "Update ThroughGC"),
    "Store": ("Text.ThroughGC<i>", "text", ""),
    "Recall": ("", "text", "ThroughGC"),
    "Plain": ("Open.Read<i>", "route", "Open.Read"),
    "Virtual": ("Open.Virtual<s>", "route", "Open.Virtual"),
    "FreshTarget": ("Read<i>", "route", "Read"),
    "OpenMethod": ("Read<s>", "route route", "Read"),
    "AddressAndCall": ("Read<i>", "", "Read Read"),
    "ExceptionRecovery": ("Divide<s> Read<i>", "route", "Divide Read"),
    "DynamicRecovery": ("Divide<i>", "hidden", "Divide"),
    "Metadata": ("First<si>", "route", "First"),
    "SavePair": ("West.First<is>", "west", ""),
    "RecallPair": ("", "west", "West.First"),
    "NonVirtualOnly": ("PlainOwner.Project<i>", "route", "PlainOwner.Project"),
    "Recover": ("", "", ""),
}
BIND_FAILURE = {"WrongOwner", "WrongImage", "WrongSignature", "OpenMethod"}
GC_SITES = {
    "Direct": "Probe", "Bound": "Probe", "Dynamic": "Probe ThroughGC", "WrongImage": "Probe",
    "Nested": "ThroughGC", "Multicast": "Probe Update ThroughGC", "Recall": "Probe ThroughGC",
    "FreshTarget": "Probe", "ExceptionRecovery": "Probe", "RecallPair": "Probe",
}
FACTORIES = {
    ("East", "Route`2", "020808", "1"): "route",
    ("West", "Route`2", "020808", "1"): "west",
    ("East", "Route`2", "020E08", "1"): "mixed",
    ("East", "Route`2", "020E0E", "1"): "text",
    ("East", "Join`3", "030E0808", "1"): "join",
    ("East", "Hidden`2", "020808", "0"): "hidden",
}
OWNERS = {
    ("East", "Mailbox`1", "0108"): "",
    ("East", "Mailbox`1", "010E"): "Text.",
    ("West", "Mailbox`1", "0108"): "West.",
    ("West", "Mailbox`1", "010E"): "WestText.",
    ("East", "Open`1", "0108"): "Open.",
    ("East", "PlainOwner`1", "0108"): "PlainOwner.",
}
ARGUMENTS = {"0A0108": "i", "0A010E": "s", "0A02080E": "is", "0A020E08": "si"}
# T Read<U>(T), U Echo<U>(U) and T Return<U>(U) can share a closed
# signature. Compare the declaration before any substitution.
DECLARATIONS = {
    "Read": "30010113001300", "Echo": "3001011E001E00", "Return": "30010113001E00",
    "ThroughGC": "30010113001300", "Forward": "30010113001300", "Update": "30010113001300",
    "First": "30020113001300", "Both": "30020213001E001E01",
    "Adjust": "3001010808", "Divide": "3001010808", "Virtual": "30010113001300",
    "Project": "30010113001300",
}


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
    for mode in ("private", "substituted", "constrained", "nonvirtual"):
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


def parse(lines):
    entries, tokens, targets, factories, collect = {}, {}, {}, {}, {}
    sites = {name: [] for name in CASES}
    used = set()
    for line in lines:
        fields = line.split("\t")
        if fields[0] == "@":
            _, rid, image, owner, types, name, signature, args = fields
            token = 0x2B000000 | int(rid)
            check(token not in targets and signature == DECLARATIONS[name], line)
            targets[token] = OWNERS[image, owner, types] + name + "<" + ARGUMENTS[args] + ">"
        elif fields[0] == "!":
            _, rid, image, name, slots, rows = fields
            token = 0x2B000000 | int(rid)
            check(token not in factories, line)
            factories[token] = FACTORIES[image, name, slots, rows]
        elif fields[0] == "&":
            _, name, offset, op, token = fields
            check(int(offset) >= 0 and int(op) == (7 if name == "Virtual" else 6), line)
            sites[name].append(targets[int(token)])
            used.add(int(token))
        elif fields[0] == "~":
            _, image, token = fields
            check(image not in collect and int(token) >> 24 == 10, line)
            collect[image] = int(token)
        elif fields[0] == "#":
            _, image, owner, name, token = fields
            prefix = "" if image == "Inspect" else "Projects."
            key = (image, prefix + owner + "::" + name)
            check(key not in tokens and int(token) >> 24 == 6, line)
            tokens[key] = int(token)
        else:
            owner, name, *values = fields
            check(owner == "Probe" and name not in entries and len(values) == len(INPUTS), line)
            check(all(-(1 << 31) <= int(x) < (1 << 31) for x in values), line)
            entries[name] = line

    check(list(entries) == list(CASES), entries)
    check(set(collect) == {"Inspect", "East", "West"}, collect)
    check(not (targets.keys() & factories.keys()) and used == set(targets), targets)
    check(Counter(factories.values()) == Counter(FACTORIES.values()), factories)
    for entry, (expected, _, _) in CASES.items():
        check(("Inspect", "Probe::" + entry) in tokens, entry)
        check(sites[entry] == expected.split(), (entry, sites[entry]))
    for entry, image, name in (("Store", "East", "ThroughGC"), ("SavePair", "West", "First")):
        key = "Projects.Mailbox`1::" + name
        check(tokens["East", key] == tokens["West", key], "expected physical MethodDef collisions")
        check(entries[entry].split("\t")[2:] == [str(tokens[image, key])] * len(INPUTS), entry)
    return entries, tokens, factories, collect


def events(name):
    if name == "Forward":
        return ["Forward.enter", *events("ThroughGC"), "Forward.return"]
    if name == "Divide":
        # The same bound target is called again after a managed failure.
        return ["Divide.enter", "Divide.throw", "Divide.unwind", "Divide.enter", "Divide.return"]
    return [name + ".enter", name + ".return"]


def audit_rows(work, fx, managed, dispatch, tokens, factories, collect, passed, images):
    def digest(path):
        return hashlib.sha256(path.read_bytes()).hexdigest()

    libraries = {digest(work / image): Path(image).stem for image in images}
    check(len(libraries) == len(images), "identical dependency images")
    caller, core = digest(work / "Inspect.dll"), digest(fx / "System.Private.CoreLib.dll")
    calls, shapes, gc = ({entry: [] for entry in passed} for _ in range(3))
    services, failures = Counter(), Counter()
    for line in managed.read_text(encoding="utf-8").splitlines():
        root, image, _, _, operand, source, definition, member, event = line.split("\t")
        entry = root.removeprefix("Probe::")
        check(entry in passed, line)
        if member.startswith("Projects."):
            library = libraries[source]
            if member.endswith("::.ctor"):
                continue
            check(int(definition, 16) == tokens[library, member], line)
            owner, name = member.split("::")
            prefix = "West." if library == "West" else ""
            if owner != "Projects.Mailbox`1":
                prefix += owner.removeprefix("Projects.").removesuffix("`1") + "."
            calls[entry].append(prefix + name + "." + event)
        elif member == "System.Reflection.MethodInfo::CreateDelegate" and event == "enter":
            check(image == caller and source == core, line)
            shapes[entry].append(factories[int(operand, 16)])
        elif member == "System.Delegate::<BindToMethodInfo>g____PInvoke|21_0" and event == "service":
            check(source == core, line)
            services[entry] += 1
        elif member == "System.Reflection.RuntimeMethodInfo::CreateDelegateInternal" and event == "throw":
            check(source == core, line)
            failures[entry] += 1

    # The GC service is reached at the exact Collect MemberRef of each
    # defining image. Its dispatch is recorded at the same IL offset.
    pending = None
    for line in dispatch.read_text(encoding="utf-8").splitlines():
        method, offset, op, operand, root, definition = line.split("\t")
        entry = root.removeprefix("Probe::")
        check(entry in passed, line)
        if pending:
            check((method, offset, root, definition) == pending and 0x10000 <= int(op, 16) < 0x20000 and
                  int(operand, 16) == 0, line)
            pending = None
        if op != "28":
            continue
        if method == root and int(operand, 16) == collect["Inspect"]:
            gc[entry].append("Probe")
        elif method in ("Projects.Mailbox`1::ThroughGC", "Projects.Mailbox`1::Update") and \
                int(operand, 16) == collect["East"]:
            check(int(definition, 16) == tokens["East", method], line)
            gc[entry].append(method.split("::")[1])
        else:
            continue
        pending = (method, offset, root, definition)
    check(pending is None, pending)
    for entry in passed:
        _, requested, bodies = CASES[entry]
        expected = [event for name in bodies.split() for event in events(name)]
        check(calls[entry] == expected * len(INPUTS), (entry, calls[entry]))
        check(shapes[entry] == requested.split() * len(INPUTS), (entry, shapes[entry]))
        check(services[entry] == len(shapes[entry]), (entry, services[entry]))
        check(failures[entry] == (entry in BIND_FAILURE) * len(INPUTS), (entry, failures[entry]))
        check(gc[entry] == GC_SITES.get(entry, "").split() * len(INPUTS), (entry, gc[entry]))


def verify(work, fx, reference, tokens, factories, collect, host, audit):
    # The replacement images preserve names and physical MethodDef order.
    # Substituted.Read changes !0 to !!0 while projecting to int -> int.
    replacements = {
        "private": ("Direct", 3, "000B", "inaccessible imported generic method"),
        "substituted": ("Direct", 4, "000B", "missing imported generic method"),
        "constrained": ("Direct", 5, "000B", "generic special constraint failed"),
        "nonvirtual": ("Virtual", 5, "0009", "unsupported imported generic method address"),
    }
    for case in ("normal", "reverse", "missing", *replacements):
        failures = {}
        names = list(CASES)
        images = ["East.dll", "West.dll"]
        if case == "reverse":
            images.reverse()
            # Change discovery order, preserving the two cross-entry roots.
            first = ["SavePair", "Store", "DynamicRecovery", "RecallPair", "Recall", "OpenMethod"]
            names = first + [name for name in reversed(names) if name not in first]
        elif case == "missing":
            images.remove("West.dll")
            names = ["WrongImage", "SavePair", "Direct", "Mixed", "Recover"]
            failures = {name: (5, "0000", "unsupported method, sections or locals") for name in names[:2]}
        elif case in replacements:
            images[0] = case + "/East.dll"
            name, status, offset, reason = replacements[case]
            failures = {name: (status, offset, reason)}
            valid = {"constrained": ["Bound", "Mixed"], "nonvirtual": ["Plain", "Direct"]}
            names = [name, *valid.get(case, ["Mixed", "Dynamic"]), "Recover"]
        dependencies = [*images, fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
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
                token = tokens["Inspect", "Probe::" + name]
                check(next(errors, "") == expected and
                      next(errors, "") == f"  invoke: 0x{token:08X}" + message, proc.stderr)
        check(next(errors, None) is None, proc.stderr)
        if audit:
            dispatch = work / (case + ".dispatch.tsv")
            audit_rows(work, fx, managed, dispatch, tokens, factories, collect, passed, images)
        print(host.name, case, f"passed={len(passed) * len(INPUTS)} rejected={(count - len(passed)) * len(INPUTS)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="receiver-delegate-") as directory:
        folder = Path(directory)
        runtime, lines = reference(folder, args.cases.resolve(strict=True))
        parsed = parse(lines)
        verify(folder, runtime, *parsed, args.plain.resolve(strict=True), False)
        verify(folder, runtime, *parsed, args.audit.resolve(strict=True), True)
