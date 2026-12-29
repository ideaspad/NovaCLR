"""Compare inherited Calendar readers and every nested DateTime edge with .NET 10.0.14."""
import argparse
from collections import Counter
import hashlib
from itertools import groupby
import json
import os
from pathlib import Path
import subprocess

HERE = Path(__file__).resolve().parent
ENTRY = "CalendarClockCases"
VERSION = "10.0.14"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def table(path):
    return [line.split("\t") for line in path.read_text(encoding="utf8").splitlines()]


def check_trace(work, image, core):
    source, target = digest(image), digest(core)
    children = {method: (il, token, name) for method, il, token, name in table(work / "children.tsv")}
    sites = table(work / "sites.tsv")
    if len(children) != 8 or len(sites) != 304 or len({row[0] for row in sites}) != 52:
        raise ValueError("Incomplete Calendar reader matrix")
    expected = []
    calls = []
    for _, group in groupby(sites, key=lambda row: row[0]):
        events = []
        for caller, token, il, op, member, method, name, outcome in group:
            calls.extend([(caller, il, op, member, caller, token)] * 5)
            if outcome == "skip":
                continue
            edge = [caller, source, token, il, member, target, method, "System.Globalization.Calendar::" + name]
            events.append(edge + ["enter"])
            if name != "get_IsReadOnly":
                first, getter, prop = children[method]
                second, leaf, ticks = children[getter]
                inner = [caller, target, method, first, getter, target, getter, "System.DateTime::" + prop]
                last = [caller, target, getter, second, leaf, target, leaf, "System.DateTime::" + ticks]
                events.extend([inner + ["enter"], last + ["enter"], last + ["return"], inner + ["return"]])
            elif outcome == "unwind":
                events.append([caller, target, method, "IL_0001", "00000000", target, method, edge[-1], "throw"])
            events.append(edge + [outcome])
        expected.extend(events * 5)

    members = {row[4] for row in sites}
    raw = [tuple(row) for row in table(work / "raw.tsv") if row[2] in ("28", "6F") and row[3] in members]
    if Counter(calls) != Counter(raw):
        raise ValueError("Unexpected Calendar MemberRef or call site")
    # Constructors and ReadOnly(Calendar) are separate migrations.
    actual = [row for row in table(work / "managed.tsv")
              if row[7] != "System.Globalization.Calendar::ReadOnly" and not row[7].endswith("::.ctor")]
    if actual != expected or Counter(row[-1] for row in actual) != {
            "enter": 3215, "return": 3210, "throw": 5, "unwind": 5}:
        raise ValueError("Unexpected Calendar or nested DateTime edge, offset, method or event order")


def verify(args):
    work = args.output.resolve()
    work.mkdir(parents=True)
    dotnet = args.dotnet.resolve(strict=True)
    root = dotnet.parent
    sdk = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref" / VERSION / "ref/net10.0"
    runtime = root / "shared/Microsoft.NETCore.App" / VERSION / "System.Runtime.dll"
    core = runtime.with_name("System.Private.CoreLib.dll")
    plain, audit = args.plain.resolve(strict=True), args.native.resolve(strict=True)
    if plain.samefile(audit):
        raise ValueError("Separate plain and audit executables required")
    env = dict(os.environ, TMP=str(work), TEMP=str(work), DOTNET_CLI_HOME=str(work),
               DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1")

    def run(label, command, rejection=None):
        result = subprocess.run(command, cwd=work, env=env, capture_output=True, timeout=180)
        (work / (label + ".log")).write_bytes(result.stdout + result.stderr)
        if rejection:
            status, diagnostic = rejection
            if (result.returncode != 1 or result.stderr.count(f"status={status}".encode()) != 5 or
                    result.stderr.count(diagnostic.encode()) != 5 or b"sentinel overwritten" in result.stderr or
                    b"PASS " in result.stdout):
                raise ValueError("Expected a controlled refusal in " + label)
        else:
            result.check_returncode()
        return result.stdout.decode().splitlines()

    oracle = work / "Oracle.dll"
    run("compile", [dotnet, sdk, "-nologo", "-noconfig", "-nostdlib+", "-optimize+", "-deterministic+",
                    "-langversion:14", "-target:exe", "-out:" + str(oracle),
                    *["-r:" + str(dll) for dll in sorted(refs.glob("*.dll"))], HERE / "Program.cs"])
    oracle.with_suffix(".runtimeconfig.json").write_text(json.dumps({"runtimeOptions": {
        "tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": VERSION},
        "rollForward": "Disable"}}))
    if run("reference", [dotnet, "exec", "--fx-version", VERSION, oracle]) != [VERSION + " 52 260"]:
        raise ValueError("Incomplete reference")
    image = work / (ENTRY + ".dll")
    cases = work / "cases.tsv"
    expected = [f"PASS {owner}::{name} 5" for owner, name, *rest in table(cases)]
    expected.append("NovaCLR priority methods=52 rows=260 exceptions=0")
    refusal = {"WrongDate": (5, "missing managed method signature"), "WrongReceiver": (3, "operand type mismatch")}
    denied = dict(table(work / "rejected.tsv"))
    if denied.keys() != refusal.keys():
        raise ValueError("Incomplete negative matrix")
    for name in denied:
        (work / (name + ".tsv")).write_text(f"{ENTRY}\t{name}" + "\t0" * 5 + "\n")
    one = work / "one.tsv"
    one.write_text(cases.read_text().splitlines()[0] + "\n")
    first_site = table(work / "sites.tsv")[0][2]
    deps = ["--load", runtime, "--load", core]
    files = [runtime, core, plain, audit, image, oracle, *work.glob("*.tsv")]
    before = {str(path): digest(path) for path in files}
    for label, host, extra in (("plain", plain, []), ("audit", audit, ["raw.tsv", "managed.tsv"])):
        if run(label, [host, *deps, image, cases, *extra]) != expected:
            raise ValueError("Unexpected " + label + " results")
        for name, (status, reason) in refusal.items():
            run(label + "-" + name, [host, *deps, image, work / (name + ".tsv")],
                (status, f"{denied[name]}: {reason}"))
        run(label + "-none", [host, image, one], (5, f"{first_site}: unbound external method"))
        run(label + "-missing", [host, "--load", runtime, image, one],
            (5, f"{first_site}: assembly: missing identity"))
        run(label + "-duplicate", [host, *deps, "--load", core, image, one],
            (5, f"{first_site}: assembly: ambiguous identity"))
    check_trace(work, image, core)
    if before != {str(path): digest(path) for path in files}:
        raise ValueError("Inputs changed")
    (work / "sha256.json").write_text(json.dumps(before, indent=2) + "\n")
    print("14 calendar types, 52 methods, 260 input rows and 25 refusals per host")
    print("1495 Calendar entries, 860 DateTime getters and 860 UTicks, 5 field faults and 25 null virtual calls")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("dotnet", "plain", "native", "output"):
        parser.add_argument("--" + key, type=Path, required=True)
    verify(parser.parse_args())
