"""Check inherited generic interfaces on closed receivers from a third image."""
import argparse
from collections import Counter
import hashlib
import os
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
SDK = "10.0.403"
RUNTIME = "10.0.14"
ENTRIES = ("Covariant", "Exact", "Contravariant", "Multiple", "Identity", "PreferExact",
           "RejectTwin", "Save", "Restore", "Control")
LIBRARIES = ("Contracts.dll", "Branches.dll", "Receivers.dll", "Twin.dll")
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)


def check_missing(missing, proc, reference):
    control = ["PASS RelayCases::Control 5", "NovaCLR priority methods=2 rows=10 exceptions=0"]
    errors = proc.stderr.decode().splitlines()
    if proc.returncode != 1 or proc.stdout.decode().splitlines() != control or len(errors) != 10:
        raise ValueError(f"Unexpected rejection or recovery when omitting {missing}")
    reason = ("IL_0006: unsupported constructed receiver" if missing == "Receivers.dll" else
              "IL_0000: unsupported method, sections or locals")
    for index, (x, wanted) in enumerate(zip(INPUTS, reference.split("\t")[2:], strict=True)):
        sentinel = 2**31 - 1 if int(wanted) == -(2**31) else -(2**31)
        message = f"RelayCases::Covariant input={x} expected={wanted} actual={sentinel} status=5"
        if errors[2 * index] != message or not errors[2 * index + 1].endswith(
                reason + " [Cases.dll!RelayCases.Covariant]"):
            raise ValueError(f"Unexpected rejection when omitting {missing} for input {x}")


def check_managed(work, trace):
    images = {hashlib.sha256(path.read_bytes()).hexdigest(): path.name for path in work.glob("*.dll")}
    calls = Counter()
    overloads = Counter()
    stack = []
    for line in trace.read_text(encoding="utf-8-sig").splitlines():
        entry, source, caller, site, operand, target, token, method, action = line.split("\t")
        if images[source] != "Cases.dll" or images[target] != "Receivers.dll":
            raise ValueError(f"Wrong image selected by {entry}")
        edge = (entry, caller, site, operand, token, method)
        if action == "enter":
            stack.append(edge)
            if method.endswith("::.ctor"):
                continue
            if not operand.startswith("2B") or not token.startswith("06"):
                raise ValueError(f"Expected a MethodSpec and a concrete MethodDef in {line}")
            calls[method] += 1
            if entry == "RelayCases::PreferExact":
                overloads[token] += 1
        elif action != "return" or not stack or stack.pop() != edge:
            raise ValueError(f"Unexpected managed return in {line}")
    if stack or sorted(overloads.values()) != [5, 5] or calls != {
        "Endpoints.Pipe`2::Read": 15, "Endpoints.Split`2::Read": 10,
        "Endpoints.Split`2::Send": 20, "Endpoints.TwoWriters`2::Send": 10,
    }:
        raise ValueError(f"Unexpected interface dispatch {calls}, overloads {overloads}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    work = args.output.resolve()
    work.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    ref = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / RUNTIME / "ref/net10.0"
    env = dict(os.environ, DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1")

    def run(label, *cmd, missing=None):
        proc = subprocess.run(cmd, cwd=work, env=env, timeout=180, capture_output=True)
        (work / (label + ".out")).write_bytes(proc.stdout)
        (work / (label + ".err")).write_bytes(proc.stderr)
        if missing:
            check_missing(missing, proc, data[0])
            return
        if proc.returncode or proc.stderr:
            raise RuntimeError(f"{label} exit {proc.returncode}, inspect {work}/{label}.err")
        return proc.stdout.decode("utf-8").splitlines()

    def build(name, source, *refs):
        run("build-" + name, dotnet, compiler, "/nostdlib+", "/nologo", "/optimize+",
            "/deterministic+", "/langversion:14", f"/reference:{ref}/System.Runtime.dll",
            f"/reference:{ref}/System.Console.dll", *(f"/reference:{r}.dll" for r in refs),
            "/target:exe" if name == "Cases" else "/target:library",
            f"/out:{name}.dll", HERE / (source + ".cs"))

    build("Contracts", "Contracts")
    build("Twin", "Contracts")
    build("Branches", "Branches", "Contracts")
    build("Receivers", "Receivers", "Contracts", "Branches")
    build("Cases", "Cases", "Contracts", "Branches", "Receivers", "Twin=Twin")
    (work / "Cases.runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App",'
        '"version":"' + RUNTIME + '"},"rollForward":"Disable"}}', encoding="ascii")
    data = run("reference", dotnet, "--fx-version", RUNTIME, "Cases.dll")
    for name, row in zip(ENTRIES, data, strict=True):
        owner, method, *values = row.split("\t")
        if owner != "RelayCases" or method != name or len(values) != 5:
            raise ValueError(row)
        if any(not -(2**31) <= int(value) < 2**31 for value in values):
            raise ValueError(row)
    (work / "cases.tsv").write_text("\n".join(data) + "\n", encoding="ascii")
    expected = [f"PASS RelayCases::{name} 5" for name in ENTRIES]
    expected.append(f"NovaCLR priority methods={len(data)} rows={len(data) * 5} exceptions=0")
    for mode, host in [("plain", args.plain), ("trace", args.native), ("audit", args.audit)]:
        if not host:
            continue
        events = None
        for order, libraries in enumerate([LIBRARIES, LIBRARIES[::-1]]):
            prefix = f"{mode}-{order}"
            output = [] if mode == "plain" else [prefix + "-trace.tsv"]
            if mode == "audit":
                output.append(prefix + "-managed.tsv")
            loads = [item for lib in libraries for item in ("--load", lib)]
            if run(prefix, host.resolve(strict=True), *loads, "Cases.dll", "cases.tsv", *output) != expected:
                raise ValueError(f"Unexpected NovaCLR results in {work}/{prefix}.out")
            current = [(work / file).read_bytes() for file in output]
            if not all(current) or (events is not None and events != current):
                raise ValueError(f"Missing or inconsistent events in {prefix}")
            events = current
            if mode == "audit":
                check_managed(work, work / output[-1])
        print(mode, len(data) * 5, "comparisons per load order, both orders passed")

    (work / "recover.tsv").write_text(data[0] + "\n" + data[-1] + "\n", encoding="ascii")
    for missing in LIBRARIES[:3]:
        loads = [item for lib in LIBRARIES if lib != missing for item in ("--load", lib)]
        run("omit-" + missing, args.plain.resolve(strict=True), *loads, "Cases.dll",
            "recover.tsv", missing=missing)
    print("plain missing dependency checks passed, 15 rejections and 15 recoveries")


if __name__ == "__main__":
    main()
