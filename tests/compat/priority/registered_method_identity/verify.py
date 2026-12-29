"""Test module-specific MethodInfo identities for imported generic classes."""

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
Owner Reflected Token TypeToken FullName Module Assembly SameType Other West Definition
Child Local OtherImage GenericBranch ForeignBranch Layer
FaultTarget FaultTypeDef FaultOpen FaultToken FaultReflected FaultSite FaultName FaultSame
FaultClosed FaultModule FaultFrame FaultDefinition BindThroughChild BaseName BaseLookup
Open Hidden Ambiguous StraightType Bound LocalBound DelegateView SwapArguments SwappedName
OtherImageToken Recover
""".split()


def check(value, why):
    if not value:
        raise AssertionError(why)


def reference(work, cases):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / FX
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libraries = ("System.Runtime", "System.Console", "System.Reflection", "System.Diagnostics.StackTrace")
    csc = [dotnet, dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll", "-nologo",
           "-noconfig", "-nostdlib+", "-langversion:14", "-deterministic+", "-optimize+", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libraries)]

    def compile_image(name, source, *links):
        target = "exe" if name == "Inspect" else "library"
        subprocess.run([*csc, f"-target:{target}", f"-out:{name}.dll", *links, cases / source],
                       cwd=work, check=True, timeout=180)

    for name in ("East", "West"):
        compile_image(name, "Parent.cs")
    compile_image("Route", "Route.cs", "-r:East.dll")
    compile_image("Inspect", "Probe.cs", "-r:East.dll", "-r:West=West.dll", "-r:Route.dll")
    runtime = {"tfm": "net10.0", "rollForward": "Disable",
               "framework": {"name": "Microsoft.NETCore.App", "version": FX}}
    (work / "Inspect.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": runtime}), encoding="ascii")
    oracle = subprocess.run([dotnet, "Inspect.dll"], cwd=work, check=True, text=True,
                            capture_output=True, timeout=180)
    check(not oracle.stderr, oracle.stderr)
    return fx, oracle.stdout.splitlines()


def parse(rows):
    result = {}
    for name, row in zip(ENTRIES, rows, strict=True):
        owner, method, *values = row.split("\t")
        check((owner, method) == ("Probe", name) and len(values) == len(INPUTS), row)
        check(all(-(1 << 31) <= int(n) < (1 << 31) for n in values), row)
        result[name] = row
    for name in ("Child", "Local", "OtherImage", "GenericBranch", "ForeignBranch", "Layer"):
        check(result[name].split("\t")[2:] == ["31"] * len(INPUTS), "invalid view oracle")
    check(result["OtherImageToken"].split("\t")[2:] == ["15"] * len(INPUTS), "missing RID collision")
    return result


def audit_calls(work, reference, path):
    digest = hashlib.sha256((work / "East.dll").read_bytes()).hexdigest()
    seen = Counter()
    rows = path.read_text(encoding="utf8").splitlines()
    for line in rows:
        root, _, _, _, _, image, token, member, event = line.split("\t")
        if member not in ("Shared.Parent`1::Pass", "Shared.Parent`1::Fail"):
            continue
        key = "FaultSite" if member.endswith("::Fail") else "Token"
        expected = int(reference[key].split("\t")[2])
        check(image == digest and int(token, 16) == expected, "wrong method origin " + line)
        seen[root, key, event] += 1
    wanted = Counter()
    for name in ENTRIES:
        if name.startswith("Fault"):
            for event in ("enter", "throw", "unwind"):
                wanted["Probe::" + name, "FaultSite", event] = len(INPUTS)
        elif name in ("Bound", "BindThroughChild", "LocalBound"):
            for event in ("enter", "return"):
                wanted["Probe::" + name, "Token", event] = len(INPUTS)
    check(wanted == seen, f"missing {wanted - seen}, extra {seen - wanted}")


def verify(work, fx, reference, host, audit):
    for case in ("normal", "derived-first", "missing"):
        names = ENTRIES
        images = ["East.dll", "West.dll", "Route.dll"]
        if case == "derived-first":
            # No previous query of Parent<int> or Parent<string> may prime the registry.
            start = ["BindThroughChild", "BaseLookup", "SwappedName", "Open", "FaultFrame"]
            names = start + [name for name in ENTRIES if name not in start]
            images.reverse()
        elif case == "missing":
            names = ["West", "Owner", "Recover"]
            images.remove("West.dll")
        images += [fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
        load = [item for image in images for item in ("--load", image)]
        sample = work / (case + ".tsv")
        sample.write_text("".join(reference[name] + "\n" for name in names), encoding="ascii")
        managed = work / (case + ".managed.tsv")
        extra = [case + ".dispatch.tsv", managed] if audit else []
        proc = subprocess.run([host, *load, "Inspect.dll", sample, *extra],
                              cwd=work, text=True, capture_output=True, timeout=240)
        missing = case == "missing"
        count = len(names)
        summary = f"NovaCLR priority methods={count} rows={count * len(INPUTS)} exceptions=0"
        passed = names[1:] if missing else names
        check(proc.returncode == int(missing), f"{case} {proc.returncode} {proc.stderr}")
        check(proc.stdout.splitlines() == [f"PASS Probe::{name} {len(INPUTS)}" for name in passed] + [summary],
              proc.stdout)
        if missing:
            if audit:
                check(not any(row.startswith("Probe::West\t") for row in
                              managed.read_text(encoding="utf8").splitlines()), "missing peer entered IL")
            errors = proc.stderr.splitlines()
            check(len(errors) == 2 * len(INPUTS), proc.stderr)
            for i, (x, value) in enumerate(zip(INPUTS, reference["West"].split("\t")[2:], strict=True)):
                sentinel = 2147483647 if int(value) == -2147483648 else -2147483648
                check(errors[2 * i] == f"Probe::West input={x} expected={value} actual={sentinel} status=5"
                      and re.fullmatch(r"  invoke: 0x06[0-9A-F]{6} IL_[0-9A-F]{4}: .+ \[Inspect.dll!Probe.West\]",
                                       errors[2 * i + 1]), proc.stderr)
        else:
            check(not proc.stderr, proc.stderr)
            if audit:
                audit_calls(work, reference, managed)
        print(host.name, case, f"passed={len(passed) * len(INPUTS)} rejected={(count - len(passed)) * len(INPUTS)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="member-identity-") as directory:
        folder = Path(directory)
        runtime, lines = reference(folder, args.cases.resolve(strict=True))
        values = parse(lines)
        verify(folder, runtime, values, args.plain.resolve(strict=True), False)
        verify(folder, runtime, values, args.audit.resolve(strict=True), True)
