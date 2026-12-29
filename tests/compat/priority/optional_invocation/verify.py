"""Compile independent probes and compare optional arguments on CoreCLR and NovaCLR."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

SDK = "10.0.403"
FX = "10.0.14"
HERE = Path(__file__).resolve().parent
# Each fixture seeds its receiver with x. Check the reference output against
# the expected change in state, including the successful argument writeback.
INSTANCE_DELTAS = {
    "Ordinary": 14, "Flagged": 11, "Explicit": -7, "NullValue": 23, "ReadProperty": 21,
    "MissingObject": 29, "Database": 31, "NullDefault": 5, "Text": 8, "VoidCall": 24, "Empty": 37,
    "Required": 41, "NoConstant": 43, "Rollback": 18, "NullReceiver": 47, "WrongReceiver": 7,
    "TooFew": 53, "Wrapped": 11, "Direct": 70, "Nested": 22, "Recovery": 24,
    "VirtualBase": 12, "VirtualOverride": 57, "Inherited": 14, "PropertyAfterInvoke": 14,
    "PropertyAfterThrow": 18, "NestedRequired": 10, "TwoTargets": 20,
    "DecimalAttribute": 87, "DateAttribute": 17,
}
CASES = {
    "InstanceOptionalCases": tuple(INSTANCE_DELTAS),
    "AttributeDefaultCases": (
        "BoxTypes", "DateBounds", "DateRaw", "DateValue", "DecimalRaw", "DecimalValue",
        "ExplicitSigned", "ExplicitUnsigned", "HasDate", "HasDecimal", "Missing", "Types"),
    "OptionalInvocationCases": (
        "DefaultInt", "Mixed", "ExplicitInt", "ExplicitNull", "RequiredMissing", "NoConstant",
        "NoIntConstant", "Database", "RejectDb", "Short", "Text", "NullDefault", "Rollback",
        "Wrapped", "Flags", "AttributeMoney", "AttributeDate", "RequiredDetails", "OptionalBinding",
        "Reuse", "ZeroArguments", "CountFirst", "FromParameter", "DateAfterGc"),
}


def run(work, *command):
    result = subprocess.run(command, cwd=work, capture_output=True, timeout=180)
    if result.returncode:
        raise RuntimeError(f"{command[0]} exited {result.returncode}\n" +
                           (result.stdout + result.stderr).decode("utf8", errors="replace"))
    return result.stdout.decode("utf8").splitlines()


def prepare(work, dotnet, name, source):
    fx = dotnet / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    refs = ["System.Runtime", "System.Console", "System.Reflection", "System.Runtime.InteropServices"]
    csc = [dotnet / "dotnet.exe", dotnet / "sdk" / SDK / "Roslyn/bincore/csc.dll",
           "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-warnaserror+",
           "-optimize+", "-deterministic+", "-debug-", *(f"-r:{fx / (x + '.dll')}" for x in refs)]
    run(work, *csc, "-target:library", "-out:Probe.dll", source)
    # Keep the reference entry point out of the application image tested by the VM.
    program = ["using System;"]
    for method in CASES[name]:
        program.extend([f'Console.Write("{name}\\t{method}");',
                        'foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })',
                        f'    Console.Write("\\t" + {name}.{method}(x));',
                        'Console.WriteLine();'])
    (work / "Oracle.cs").write_text("\n".join(program), encoding="utf8")
    run(work, *csc, "-target:exe", "-out:Oracle.dll", "-r:Probe.dll", "Oracle.cs")
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {
        "name": "Microsoft.NETCore.App", "version": FX}}}
    (work / "Oracle.runtimeconfig.json").write_text(json.dumps(config), encoding="utf8")
    rows = run(work, dotnet / "dotnet.exe", "--fx-version", FX, "Oracle.dll")
    for line, method in zip(rows, CASES[name], strict=True):
        owner, entry, *tokens = line.split("\t")
        values = list(map(int, tokens))
        if name == "InstanceOptionalCases":
            delta = INSTANCE_DELTAS[method]
            expected = [((x + delta + 2**31) % 2**32) - 2**31 for x in (0, 1, -1, -(2**31), 2**31 - 1)]
            if values != expected:
                raise ValueError(f"unexpected reference state for {method}: {values} versus {expected}")
        if (owner != name or entry != method or len(values) != 5 or len(set(values)) < 2 or
                any(not -(1 << 31) <= x < (1 << 31) for x in values)):
            raise ValueError(f"invalid reference result {line}")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")


def audit_instances(work, host, deps, runtime, plain):
    rows = run(work, host, *deps, "Probe.dll", "cases.tsv", "raw.tsv", "managed.tsv")
    if rows != plain:
        raise ValueError("plain and audit outputs disagree")
    core = hashlib.sha256((runtime / "System.Private.CoreLib.dll").read_bytes()).hexdigest()
    app = hashlib.sha256((work / "Probe.dll").read_bytes()).hexdigest()
    counts = Counter()
    missing = Counter()
    for line in (work / "managed.tsv").read_text(encoding="utf8").splitlines():
        row = line.split("\t")
        if len(row) != 9:
            continue
        target, event = row[7:]
        if target.startswith("System.") and row[5] != core:
            raise ValueError(f"unexpected CoreLib target in {line}")
        if target.startswith(("Ledger::", "DoubleLedger::")) and row[5] != app:
            raise ValueError(f"unexpected application target in {line}")
        counts[target, event] += 1
        if target == "System.Reflection.MethodBase::HandleTypeMissing":
            missing[row[0], event] += 1

    # One missing slot is normal. Count every nested dispatch and retry,
    # and require zero substitutions on count errors or explicit nulls.
    slots = dict.fromkeys(INSTANCE_DELTAS, 1)
    slots.update(Flagged=2, NullValue=0, Database=0, Empty=0, Rollback=2, NullReceiver=0,
                 TooFew=0, Nested=2, Recovery=3, PropertyAfterThrow=2, NestedRequired=2)
    expected = Counter()
    for method, count in slots.items():
        entry = f"InstanceOptionalCases::{method}"
        faults = 5 if method in ("Required", "NestedRequired") else 0
        expected[entry, "callback"] = count * 5
        expected[entry, "callback-return"] = count * 5 - faults
        expected[entry, "callback-unwind"] = faults
    if missing != expected:
        raise ValueError(f"missing-value trace mismatch {missing - expected} {expected - missing}")
    for target, event, total in (
            ("System.ArgumentException::.ctor", "enter", 10),
            ("System.Reflection.PropertyInfo::GetValue", "service", 20),
            ("DoubleLedger::Charge", "callback", 10),
            ("DoubleLedger::Charge", "callback-return", 10),
            ("Ledger::Charge", "callback", 0)):
        if counts[target, event] != total:
            raise ValueError(f"unexpected {target} {event} count {counts[target, event]}")
    for getter in ("get_DefaultValue", "get_HasDefaultValue", "get_RawDefaultValue"):
        target = "System.Reflection.RuntimeParameterInfo::" + getter
        if not counts[target, "enter"] or counts[target, "enter"] != counts[target, "return"]:
            raise ValueError(f"missing or unbalanced {target} calls")
    print("Verified instance missing arguments, exception construction, properties and overrides")


def verify(work, dotnet, host, name, source, audit=None):
    work.mkdir()
    prepare(work, dotnet, name, source)
    runtime = dotnet / "shared/Microsoft.NETCore.App" / FX
    libs = ("Microsoft.VisualBasic.Core", "System.Runtime", "System.Private.CoreLib")
    deps = [arg for lib in libs for arg in ("--load", runtime / (lib + ".dll"))]
    lines = run(work, host, *deps, "Probe.dll", "cases.tsv")
    methods = len(CASES[name])
    summary = f"NovaCLR priority methods={methods} rows={methods * 5} exceptions=0"
    if lines != [f"PASS {name}::{entry} 5" for entry in CASES[name]] + [summary]:
        raise ValueError(f"unexpected {name} results\n" + "\n".join(lines))
    print(name, summary)
    if audit and name == "InstanceOptionalCases":
        audit_instances(work, audit, deps, runtime, lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--audit", type=Path, help="check instance calls with bcl_audit_host")
    parser.add_argument("--cases", type=Path, default=HERE)
    parser.add_argument("--attributes", type=Path, default=HERE.parent / "attribute_defaults" / "AttributeDefaultCases.cs")
    parser.add_argument("--instances", type=Path, default=HERE / "InstanceOptionalCases.cs")
    parser.add_argument("--dotnet", type=Path, default=Path("C:/Program Files/dotnet"))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="optional-probes-") as folder:
        for name in CASES:
            source = {"AttributeDefaultCases": args.attributes,
                      "InstanceOptionalCases": args.instances}.get(name, args.cases / (name + ".cs"))
            verify(Path(folder) / name, args.dotnet.resolve(strict=True), args.native.resolve(strict=True),
                   name, source.resolve(strict=True), args.audit.resolve(strict=True) if args.audit else None)


if __name__ == "__main__":
    main()
