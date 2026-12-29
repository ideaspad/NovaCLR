"""Verify MethodInfo.CreateDelegate with embedded or imported generic delegates."""

from collections import Counter
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FX, SDK = "10.0.14", "10.0.403"
INPUTS = (0, 1, -1, -2147483648, 2147483647)
ENTRIES = """
WrongReturn WrongArgument WrongArity WrongPredicate Discard Invoke Static Distinct Combine
TextResult Foreign Open OpenStatic Store Recall Boolean Action WrongAction WrongSignedness
Unknown Direct FromStatic Collisions Receivers MethodArguments OpenImported Phantom Reordered
WrongImported BooleanImported WrongBooleanImported VoidImported SaveImported RecallImported
ClosedBoolean Pair ConstrainedText ObjectIdentity Recover
""".split()
BIND_FAILURE = """
WrongReturn WrongArgument WrongArity WrongPredicate Foreign Open OpenStatic WrongAction WrongSignedness
Receivers OpenImported WrongImported WrongBooleanImported
""".split()

# The name and exact GenericInst suffix distinguish identity even where
# the CLI evaluation-stack types of two Invoke signatures coincide.
SHAPES = {
    ("Predicate`1", "0108"): "predicate",
    ("Func`2", "020E08"): "parse",
    ("Func`1", "0108"): "getter",
    ("Func`2", "020802"): "test",
    ("Func`2", "020808"): "map",
    ("Converter`2", "020808"): "convert",
    ("Converter`2", "020E0E"): "text",
    ("Action`1", "0108"): "sink",
}
# Scope, name, complete argument list and expected number of TypeSpec rows.
# Mark's parameter is unused in Invoke. Its two closed types must stay distinct.
IMPORTED = {
    ("West", "Converter`2", "020808", 0): "foreign",
    ("East", "Route`2", "020808", 1): "east",
    ("West", "Route`2", "020808", 1): "west",
    ("East", "Mark`1", "0108", 0): "intmark",
    ("East", "Mark`1", "010E", 0): "textmark",
    ("East", "Reverse`2", "02080E", 1): "reverse",
    ("East", "Check`1", "0108", 1): "check",
    ("East", "Record`1", "0108", 0): "record",
    ("East", "Route`2", "020802", 1): "boolean",
    ("East", "Duo`3", "030E0808", 1): "pair",
    ("East", "Variant`2", "020E0E", 1): "constrained",
    ("East", "Route`2", "021C1C", 1): "object",
}
FACTORIES = {
    "WrongReturn": "predicate", "WrongArgument": "parse", "WrongArity": "getter",
    "WrongPredicate": "test", "Discard": "map", "Invoke": "map", "Static": "convert convert",
    "Distinct": "convert map", "Combine": "convert map", "TextResult": "text",
    "Foreign": "map map map", "Open": "convert convert", "OpenStatic": "map map",
    "Store": "convert", "Recall": "convert", "Boolean": "predicate test", "Action": "sink sink",
    "WrongAction": "sink", "WrongSignedness": "map", "Unknown": "foreign",
    "Direct": "east", "FromStatic": "east", "Collisions": "east west",
    "Receivers": "west west east", "MethodArguments": "east east", "OpenImported": "east east",
    "Phantom": "intmark textmark", "Reordered": "reverse", "WrongImported": "reverse",
    "BooleanImported": "check", "WrongBooleanImported": "check", "VoidImported": "record record",
    "SaveImported": "west", "RecallImported": "west",
    "ClosedBoolean": "boolean", "Pair": "pair", "ConstrainedText": "constrained", "ObjectIdentity": "object",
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
    for folder in ("ordinary", "swapped", "constrained"):
        (work / folder).mkdir()
        compile_image(folder + "/West", "Targets.cs", "-define:WEST," + folder.upper())
    runtime = {"tfm": "net10.0", "rollForward": "Disable",
               "framework": {"name": "Microsoft.NETCore.App", "version": FX}}
    (work / "Inspect.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": runtime}), encoding="ascii")
    oracle = subprocess.run([dotnet, "Inspect.dll"], cwd=work, text=True, capture_output=True, timeout=180)
    check(oracle.returncode == 0, oracle.stdout + oracle.stderr)
    check(not oracle.stderr, oracle.stderr)
    return fx, oracle.stdout.splitlines()


def parse(lines):
    entries, tokens, signatures, targets = {}, {}, {}, {}
    for line in lines:
        fields = line.split("\t")
        if fields[0] == "!":
            _, rid, scope, name, slots, matches = fields
            token = 0x2B000000 | int(rid)
            check(token not in signatures, line)
            if scope == "System.Runtime":
                check(matches == "0", line)
                signatures[token] = SHAPES[name, slots]
            else:
                signatures[token] = IMPORTED[scope, name, slots, int(matches)]
        elif fields[0] == "@":
            _, rid, scope, name, closure = fields
            token = 0x2B000000 | int(rid)
            check(token not in targets, line)
            targets[token] = (scope, name, closure)
        elif fields[0] == "#":
            _, lib, name, token = fields
            check((lib, name) not in tokens and int(token) >> 24 == 6, line)
            tokens[lib, name] = int(token)
        else:
            owner, name, *values = fields
            check(owner == "Probe" and name not in entries and len(values) == len(INPUTS), line)
            check(all(-(1 << 31) <= int(value) < (1 << 31) for value in values), line)
            entries[name] = line
    check(list(entries) == ENTRIES, list(entries))
    expected_targets = {
        ("East", "Echo", "0A0108"), ("East", "Echo", "0A010E"), ("East", "Show", "0A0108"),
        ("East", "Apply", "0A0108"), ("East", "Apply", "0A010E"), ("East", "Fuse", "0A010E"),
        ("West", "Apply", "0A0108"), ("West", "Apply", "0A010E"),
    }
    check(Counter(targets.values()) == Counter(expected_targets), targets)
    check(not (targets.keys() & signatures.keys()), "target and factory MethodSpec rows overlap")
    expected = Counter("predicate parse getter test map convert convert text map predicate test sink sink foreign".split())
    expected.update("east east west intmark textmark reverse reverse check check record record".split())
    expected.update("boolean pair constrained object".split())
    check(Counter(signatures.values()) == expected, signatures)
    check(tokens["East", "Apply"] == tokens["West", "Apply"], "fixture needs colliding physical MethodDefs")
    check(entries["Store"].split("\t")[2:] == [str(tokens["East", "Apply"])] * len(INPUTS), entries["Store"])
    check(entries["SaveImported"].split("\t")[2:] == [str(tokens["West", "Apply"])] * len(INPUTS),
          entries["SaveImported"])
    return entries, tokens, signatures


def audit_rows(work, fx, trace, tokens, signatures, passed, images):
    def digest(path):
        return hashlib.sha256(path.read_bytes()).hexdigest()

    libraries = {digest(work / lib): Path(lib).stem for lib in images}
    check(len(libraries) == len(images), "identical dependency images")
    caller, core = digest(work / "Inspect.dll"), digest(fx / "System.Private.CoreLib.dll")
    actual, wanted, distinct = Counter(), Counter(), set()
    for row in trace.read_text(encoding="utf-8").splitlines():
        root, image, _, _, operand, source, token, member, event = row.split("\t")
        entry = root.removeprefix("Probe::")
        check(entry in passed, row)
        if source in libraries and not member.endswith("::.ctor"):
            library = libraries[source]
            check(member.startswith("Projects.Router::"), row)
            name = member.split("::")[1]
            check(int(token, 16) == tokens[library, name], row)
            actual[entry, library, name, event] += 1
        elif member == "System.Reflection.MethodInfo::CreateDelegate" and event == "enter":
            key = int(operand, 16)
            check(image == caller and source == core and key in signatures, row)
            actual[entry, signatures[key]] += 1
            distinct.add(key)
        elif member == "System.Delegate::<BindToMethodInfo>g____PInvoke|21_0" and event == "service":
            check(source == core, row)
            actual[entry, "service"] += 1
        elif member == "System.Reflection.RuntimeMethodInfo::CreateDelegateInternal" and event == "throw":
            check(source == core, row)
            actual[entry, "failure"] += 1

    for entry in passed:
        for shape in FACTORIES.get(entry, "").split():
            wanted[entry, shape] += len(INPUTS)
            wanted[entry, "service"] += len(INPUTS)
        if entry in BIND_FAILURE:
            wanted[entry, "failure"] += len(INPUTS)

    def visits(member, names, library="East"):
        for name in names.split():
            if name in passed:
                for event in ("enter", "return"):
                    wanted[name, library, member, event] += len(INPUTS)

    visits("Echo", "WrongReturn WrongArgument WrongArity TextResult WrongAction Recover")
    visits("Apply", "WrongPredicate Invoke Distinct Combine Foreign Open Recall")
    visits("Echo", "WrongImported ConstrainedText")
    visits("Fuse", "Pair")
    visits("Apply", "Unknown Direct Collisions Collisions Receivers MethodArguments OpenImported Phantom")
    visits("Apply", "WrongBooleanImported")
    visits("Apply", "Foreign Receivers RecallImported", "West")
    visits("Show", "Static OpenStatic FromStatic")
    check(actual == wanted, f"missing {wanted - actual}, extra {actual - wanted}")
    if "Foreign" in passed:
        check(distinct == set(signatures), distinct)


def verify(work, fx, reference, tokens, signatures, host, audit):
    for case in ("normal", "reverse", "missing", "ordinary", "swapped", "constrained"):
        failures = {}
        names = ENTRIES
        images = ["East.dll", "West.dll"]
        if case == "reverse":
            # Start with an open definition. Keep Store and Recall in one heap.
            first = ["OpenImported", "SaveImported", "RecallImported", "Open", "OpenStatic",
                     "Action", "Store", "Recall"]
            names = first + [name for name in names if name not in first]
            images.reverse()
        elif case == "missing":
            images.remove("West.dll")
            names = ["Foreign", "Unknown", "Collisions", "Direct", "Open", "Recover"]
            failures = {"Foreign": (5, "0000", "unsupported method, sections or locals"),
                        "Unknown": (5, "001A", "unsupported delegate method argument"),
                        "Collisions": (5, "0000", "unsupported method, sections or locals")}
        elif case == "ordinary":
            # A homonymous generic class cannot be treated as a delegate.
            images[-1] = "ordinary/West.dll"
            names = ["Unknown", "Static", "Discard", "Recover"]
            failures = {"Unknown": (5, "001A", "unsupported delegate method argument")}
        elif case in ("swapped", "constrained"):
            # The swapped open signatures project to the same int -> int.
            # The constrained definition forbids the actual first argument.
            images[-1] = case + "/West.dll"
            names = ["Collisions", "Receivers", "Direct", "Open", "Recover"]
            if case == "swapped":
                failures = {"Collisions": (5, "0070", "unsupported constructed receiver"),
                            "Receivers": (5, "0096", "unsupported constructed receiver")}
            else:
                failures = {"Collisions": (5, "0000", "unsupported method, sections or locals"),
                            "Receivers": (5, "0000", "unsupported method, sections or locals")}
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
                check(next(errors, "") == expected and
                      re.fullmatch(r"  invoke: 0x06[0-9A-F]{6}" + re.escape(message), next(errors, "")), proc.stderr)
        check(next(errors, None) is None, proc.stderr)
        if audit:
            audit_rows(work, fx, managed, tokens, signatures, passed, images)
        print(host.name, case, f"passed={len(passed) * len(INPUTS)} rejected={(count - len(passed)) * len(INPUTS)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="embedded-delegate-") as directory:
        folder = Path(directory)
        runtime, lines = reference(folder, args.cases.resolve(strict=True))
        values, methods, specs = parse(lines)
        verify(folder, runtime, values, methods, specs, args.plain.resolve(strict=True), False)
        verify(folder, runtime, values, methods, specs, args.audit.resolve(strict=True), True)
