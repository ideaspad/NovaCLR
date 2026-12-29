"""Check Calendar slot dispatch, qualified overrides and call/callvirt null semantics."""
import argparse
from collections import Counter
import hashlib
from itertools import groupby
import json
import os
from pathlib import Path
import subprocess


HERE = Path(__file__).resolve().parent
ENTRY = "CalendarOverrideCases"
VERSION = "10.0.14"
SDK = "10.0.403"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check_trace(work, core):
    sites = [row.split("\t") for row in (work / "sites.tsv").read_text().splitlines()]
    if len(sites) != 98 or len({row[0] for row in sites}) != 95 or len({row[7] for row in sites}) != 12:
        raise ValueError("Incomplete calendar override matrix")
    shared = [row for row in sites if row[0] == ENTRY + "::SharedSlot"]
    if (len(shared) != 4 or len({row[3] for row in shared}) != 1 or
            [row[2] for row in shared] != ["6F", "28", "6F", "28"] or
            shared[0][1] != shared[2][1] or shared[1][1] != shared[3][1] or
            shared[0][7] == shared[2][7] or shared[1][7] != shared[3][7]):
        raise ValueError("Missing repeated virtual and direct calls to the shared slot")
    source = digest(work / f"{ENTRY}.dll")
    target = digest(core)
    expected = []
    calls = []
    for _, group in groupby(sites, key=lambda row: row[0]):
        invocation = []
        for caller, il, op, member, outer, token, mvid, method, name in group:
            if not mvid or caller != outer or not name.endswith("::get_AlgorithmType"):
                raise ValueError(f"Bad site record {caller}")
            calls.extend([(caller, il, op, member, outer, token)] * 5)
            if caller.endswith("NullVirtual"):
                continue  # The caller checks for null before entering the getter.
            edge = "\t".join((caller, source, token, il, member, target, method, name))
            invocation += [edge + "\tenter", edge + "\treturn"]
        expected += invocation * 5
    raw = [tuple(row.split("\t")) for row in (work / "raw.tsv").read_text().splitlines()]
    if Counter(row for row in raw if row[2] in ("28", "6F")) != Counter(calls):
        raise ValueError("Missing or unexpected concrete call site")
    if (work / "managed.tsv").read_text().splitlines() != expected:
        raise ValueError("Unexpected calendar implementation, call order or event")


def check_gregorian(work, core, image, variant):
    targets = dict()
    for row in (work / "gregorian-targets.tsv").read_text().splitlines():
        token, method, name = row.split("\t")
        targets[token] = (method, name)
    if len(targets) != 23 or len(set(targets.values())) != 23:
        raise ValueError("Expected 23 distinct Gregorian overrides including both year-window accessors")
    calls = Counter()
    source, target = digest(image), digest(core)
    expected = []
    for row in (work / f"{variant}-raw.tsv").read_text().splitlines():
        caller, il, op, member, outer, token = row.split("\t")
        if op != "6F" or member not in targets:
            continue
        if outer != caller or not caller.startswith("CalendarGapCases::"):
            raise ValueError("Unexpected Gregorian caller")
        calls[member] += 1
        method, name = targets[member]
        if name.endswith("::get_AlgorithmType"):
            edge = "\t".join((caller, source, token, il, member, target, method, name))
            expected.extend([edge + "\tenter", edge + "\treturn"])
    if set(calls) != set(targets) or any(n < 5 or n % 5 for n in calls.values()):
        raise ValueError("A concrete Gregorian method was not exercised on all five inputs")
    # Other calls can also transition to managed IL as their own migrations land.
    events = [row for row in (work / f"{variant}-managed.tsv").read_text().splitlines()
              if "::get_AlgorithmType\t" in row]
    if len(expected) != 10 or events != expected:
        raise ValueError("Missing managed Gregorian algorithm getter")


def verify(args):
    work = args.output.resolve()
    work.mkdir(parents=True)
    env = os.environ.copy()
    env.update(TMP=str(work), TEMP=str(work), DOTNET_CLI_HOME=str(work),
               DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1")
    dotnet = args.dotnet.resolve(strict=True)
    root = dotnet.parent
    core_dir = root / "shared" / "Microsoft.NETCore.App" / VERSION
    runtime = core_dir / "System.Runtime.dll"
    core = core_dir / "System.Private.CoreLib.dll"
    sdk = root / "sdk" / SDK / "Roslyn" / "bincore" / "csc.dll"
    refs = root / "packs" / "Microsoft.NETCore.App.Ref" / VERSION / "ref" / "net10.0"
    plain, audit = args.plain.resolve(strict=True), args.native.resolve(strict=True)
    if plain.samefile(audit):
        raise ValueError("Use separate plain and audit hosts")
    oracle = work / "Oracle.dll"

    def run(name, command, *, directory=work, refusal=None, status=5):
        result = subprocess.run(command, cwd=directory, env=env, capture_output=True, timeout=180)
        (work / f"{name}.log").write_bytes(result.stdout + result.stderr)
        if refusal:
            count = 5 * len(command[-1].read_text().splitlines())
            if (result.returncode != 1 or result.stderr.count(f"status={status}".encode()) != count or
                    result.stderr.count(refusal) != count or b"sentinel overwritten" in result.stderr or
                    b"PASS " in result.stdout):
                raise ValueError(f"Expected a controlled refusal in {name}.log")
        else:
            result.check_returncode()
        return result.stdout.decode().splitlines()

    compiler = [dotnet, sdk, "-nologo", "-noconfig", "-nostdlib+", "-optimize+", "-deterministic+",
                "-langversion:14", *["-r:" + str(assembly) for assembly in sorted(refs.glob("*.dll"))]]
    gregorian = work / "CalendarGapCases.dll"
    virtual = work / "virtual" / gregorian.name
    virtual.parent.mkdir()
    run("compile-fixture", [*compiler, "-target:library", "-out:" + str(virtual),
                            HERE / "CalendarGapCases.cs"])
    run("compile", [*compiler, "-target:exe", "-out:" + str(oracle),
                    HERE / "Program.cs", HERE / "GregorianOverrides.cs"])
    oracle.with_suffix(".runtimeconfig.json").write_text(json.dumps({"runtimeOptions": {
        "tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": VERSION},
        "rollForward": "Disable"}}))
    reference = [dotnet, "exec", "--fx-version", VERSION, oracle]
    if run("reference", reference) != [f"{VERSION} 95 475"]:
        raise ValueError("Incomplete calendar reference")
    wrong = work / "wrong"
    wrong.mkdir()
    if run("reference-wrong", [*reference, "--wrong-result"], directory=wrong) != [
            "Rejected mismatched enum return."]:
        raise ValueError("Reference accepted the wrong enum")
    owner = work / "owner"
    owner.mkdir()
    if run("reference-owner", [*reference, "--wrong-owner"], directory=owner) != [
            "Rejected unrelated getter owner."]:
        raise ValueError("Reference accepted an unrelated getter owner")
    receiver = work / "receiver"
    receiver.mkdir()
    if run("reference-receiver", [*reference, "--wrong-receiver"], directory=receiver) != [
            "Incompatible calendar receiver."]:
        raise ValueError("Expected an incompatible receiver")
    image = work / f"{ENTRY}.dll"
    cases = work / "cases.tsv"
    rows = cases.read_text().splitlines()
    expected = [f"PASS {ENTRY}::{line.split()[1]} 5" for line in rows]
    expected.append("NovaCLR priority methods=95 rows=475 exceptions=0")
    gregorian_values = work / "gregorian.tsv"
    inputs = [runtime, core, plain, audit, image, cases, work / "sites.tsv", wrong / image.name,
              owner / image.name, receiver / image.name, gregorian, virtual, gregorian_values,
              work / "gregorian-targets.tsv"]
    before = {str(file): digest(file) for file in inputs}
    dependencies = ["--load", runtime, "--load", core]
    single = work / "one.tsv"
    single.write_text(rows[1] + "\n")
    both = work / "both.tsv"
    both.write_text(rows[1] + "\n" + next(row for row in rows if row.split()[1] == "GregorianCalendarBaseVirtual") + "\n")
    for label, host, extra in (("plain", plain, []), ("audit", audit, ["raw.tsv", "managed.tsv"])):
        run(label + "-wrong", [host, *dependencies, wrong / image.name, both],
            refusal=b"IL_0006: missing managed method signature")
        run(label + "-owner", [host, *dependencies, owner / image.name, single],
            refusal=b"IL_0006: unbound external method")
        run(label + "-receiver", [host, *dependencies, receiver / image.name, both],
            refusal=b"IL_0006: operand type mismatch", status=3)
        run(label + "-none", [host, image, both],
            refusal=b"IL_0006: unbound external method")
        run(label + "-no-facade", [host, "--load", core, image, both],
            refusal=b"IL_0006: unbound external method")
        run(label + "-missing", [host, "--load", runtime, image, both],
            refusal=b"IL_0006: assembly: missing identity")
        run(label + "-duplicate", [host, *dependencies, "--load", core, image, both],
            refusal=b"IL_0006: assembly: ambiguous identity")
        if run(label, [host, *dependencies, image, cases, *extra]) != expected:
            raise ValueError(f"Unexpected {label} host results")
        for variant, fixture in (("virtual", virtual), ("gregorian", gregorian)):
            trace = [variant + "-" + name for name in extra]
            result = run(label + "-" + variant, [host, *dependencies, fixture, gregorian_values, *trace])
            if result[-1:] != ["NovaCLR priority methods=5 rows=25 exceptions=0"]:
                raise ValueError(f"Unexpected {variant} host results")
    check_trace(work, core)
    check_gregorian(work, core, gregorian, "gregorian")
    check_gregorian(work, core, virtual, "virtual")
    if before != {str(file): digest(file) for file in inputs}:
        raise ValueError("Calendar inputs changed")
    (work / "sha256.json").write_text(json.dumps(before, indent=2) + "\n")
    print("Calendar base and 11 overrides, methods=95 rows=475 per host, managed returns=415, null virtual calls=75")
    print("Gregorian overrides=23 accessors/methods, virtual and qualified caller rows=25 each per host")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", required=True, type=Path)
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    verify(parser.parse_args())
