"""Check imported MethodSpec delegates, their defining MethodDefs and failed binds."""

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
Direct Rebind NonGeneric Closed Flags SameSignature Wrong Foreign Virtual Incompatible Open OpenStatic
Owner WrongOwner Ordered Owners Arguments NewReceiver Plain Static StaticOpen OpenOwner WrongReturn
WrongArgument WrongArity Token Store Reopen StaticTypes Unbound StaticStore StaticRecall Recover
""".split()
REJECTED = """
Wrong Foreign Incompatible Open OpenStatic WrongOwner StaticOpen OpenOwner WrongReturn WrongArgument
WrongArity StaticTypes Unbound
""".split()


def check(value, why):
    if not value:
        raise AssertionError(why)


def reference(work, cases):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / FX
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libraries = ("System.Runtime", "System.Console", "System.Reflection")
    csc = [dotnet, dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll", "-nologo",
           "-noconfig", "-nostdlib+", "-langversion:14", "-deterministic+", "-optimize+", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libraries)]

    def compile_image(name, source, *links):
        target = "exe" if name == "Inspect" else "library"
        subprocess.run([*csc, f"-target:{target}", f"-out:{name}.dll", *links, cases / source],
                       cwd=work, check=True, timeout=180)

    for name in ("East", "West"):
        compile_image(name, "Targets.cs", f"-define:{name.upper()}")
    compile_image("Inspect", "Probe.cs", "-r:East.dll", "-r:West=West.dll")
    (work / "invalid").mkdir()
    compile_image("invalid/East", "Targets.cs", "-define:INVALID")
    runtime = {"tfm": "net10.0", "rollForward": "Disable",
               "framework": {"name": "Microsoft.NETCore.App", "version": FX}}
    (work / "Inspect.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": runtime}), encoding="ascii")
    oracle = subprocess.run([dotnet, "Inspect.dll"], cwd=work, check=True, text=True,
                            capture_output=True, timeout=180)
    check(not oracle.stderr, oracle.stderr)
    return fx, oracle.stdout.splitlines()


def parse(lines):
    methods, tokens = {}, {}
    for line in lines:
        if line.startswith("#\t"):
            _, library, member, token = line.split("\t")
            key = library, member
            check(key not in tokens and int(token) >> 24 == 6, line)
            tokens[key] = int(token)
        else:
            owner, name, *values = line.split("\t")
            check(owner == "Probe" and name not in methods and len(values) == len(INPUTS), line)
            check(all(-(1 << 31) <= int(v) < (1 << 31) for v in values), line)
            methods[name] = line
    check(list(methods) == ENTRIES, "missing or reordered reference entry")
    token = tokens["East", "Projects.Router::Apply"]
    check(token == tokens["West", "Projects.Router::Apply"], "expected colliding MethodDefs")
    for name, value in (("Token", token), ("Closed", 31), ("Flags", 31)):
        check(methods[name].split("\t")[2:] == [str(value)] * len(INPUTS), methods[name])
    return methods, tokens


def check_audit(work, fx, path, tokens, names, invalid):
    east = "invalid/East.dll" if invalid else "East.dll"
    digests = {hashlib.sha256((work / file).read_bytes()).hexdigest(): lib
               for lib, file in (("East", east), ("West", "West.dll"))}
    core = hashlib.sha256((fx / "System.Private.CoreLib.dll").read_bytes()).hexdigest()
    check(len(digests) == 2, "identical library images")
    seen, wanted = Counter(), Counter()
    for row in path.read_text(encoding="utf-8").splitlines():
        root, _, _, _, operand, image, token, member, event = row.split("\t")
        entry = root.removeprefix("Probe::")
        check(entry in names, row)
        if image in digests and not member.endswith("::.ctor"):
            library = digests[image]
            check(int(token, 16) == tokens[library, member], "wrong defining MethodDef " + row)
            seen[entry, library, member, event] += 1
            if entry == "StaticOpen" and event == "enter":
                seen["static edge", int(operand, 16) >> 24] += 1
        elif member == "System.Reflection.RuntimeMethodInfo::CreateDelegateInternal" and event == "throw":
            check(image == core, row)
            seen[entry, "bind failure"] += 1
        elif member == "System.Reflection.RuntimeMethodInfo::GetGenericArguments" and event == "enter":
            check(image == core, row)
            seen[entry, "enter"] += 1
        elif member == "System.RuntimeMethodHandle::GetMethodInstantiation" and event == "service":
            check(image == core, row)
            seen[entry, "service"] += 1

    # These counts include successful recovery calls. A failed bind must not
    # enter the rejected body. Metadata-only probes have zero body visits.
    def visits(member, entries, count=1, library="East"):
        for entry in entries.split():
            if entry in names:
                for event in ("enter", "return"):
                    wanted[entry, library, "Projects." + member, event] += count * len(INPUTS)

    visits("Router::Apply", "Direct Foreign Store")
    visits("Router::Apply", "Rebind SameSignature Reopen", 2)
    visits("Router::Apply", "Foreign", library="West")
    visits("Router::Echo", "NonGeneric Open WrongReturn WrongArgument WrongArity Recover")
    visits("Router::Echo", "Wrong", 2)
    visits("Router::Show", "OpenStatic Static StaticStore StaticRecall")
    visits("Router::Show", "StaticOpen StaticTypes", 2)
    visits("Router::Plain", "Plain")
    visits("Derived::Apply", "Virtual Incompatible")
    visits("Handler`1::Echo", "Owner WrongOwner OpenOwner")
    visits("Handler`1::Concurrent", "Ordered")
    visits("Pair`2::Pick", "Owners")
    if "StaticOpen" in names:
        # The direct MethodSpec and the delegate Invoke MemberRef share
        # the target MethodDef. Both edges must retain their original IL.
        for table in (43, 10):
            wanted["static edge", table] = len(INPUTS)
    for entry in REJECTED:
        if entry in names:
            wanted[entry, "bind failure"] = len(INPUTS)
    for entry, calls in (("Arguments", 1), ("Reopen", 1), ("StaticTypes", 2)):
        if entry in names:
            for event in ("enter", "service"):
                wanted[entry, event] = len(INPUTS) * calls
    check(seen == wanted, f"missing {wanted - seen}, extra {seen - wanted}")


def verify(work, fx, reference, tokens, host, audit):
    for case in ("normal", "reverse", "missing", "invalid"):
        failures = {}
        names = ENTRIES
        images = ["East.dll", "West.dll"]
        if case == "reverse":
            # Exercise an unbound MethodDef before the matching MethodSpecs.
            # Preserve the two Store / Recall pairs in the same image heap.
            first = ["Unbound", "Open", "StaticStore", "StaticRecall", "Owner"]
            names = first + [name for name in ENTRIES if name not in first]
            images.reverse()
        elif case == "missing":
            images.remove("West.dll")
            names = ["Foreign", "Unbound", "Recover"]
            failures = {"Foreign": (5, "0000", "unsupported method, sections or locals")}
        elif case == "invalid":
            images[0] = "invalid/East.dll"
            failures = {
                "Static": (5, "0001", "generic special constraint failed"),
                "Plain": (5, "0006", "unsupported imported generic body"),
                "NonGeneric": (4, "0007", "missing imported generic method"),
            }
            names = [*failures, "Direct"]
        images += [fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
        load = [item for image in images for item in ("--load", image)]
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
            check_audit(work, fx, managed, tokens, passed, case == "invalid")
        print(host.name, case, f"passed={len(passed) * len(INPUTS)} rejected={(count - len(passed)) * len(INPUTS)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="generic-delegate-") as directory:
        folder = Path(directory)
        runtime, lines = reference(folder, args.cases.resolve(strict=True))
        values, methods = parse(lines)
        verify(folder, runtime, values, methods, args.plain.resolve(strict=True), False)
        verify(folder, runtime, values, methods, args.audit.resolve(strict=True), True)
