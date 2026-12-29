"""Compare nested application fields and their projected frames to .NET 10."""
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
ENTRIES = ("Control", "Simple", "Direct", "Methods", "ReplaceField", "Exchange",
           "Identity", "MixedParameters", "NullFlow", "Vector", "TwinCast",
           "ReferenceChange", "TextVectors", "Save", "Restore")
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)


def check_managed(work, trace):
    images = {hashlib.sha256(path.read_bytes()).hexdigest(): path.name for path in work.glob("*.dll")}
    calls = Counter()
    stack = []
    for line in trace.read_text(encoding="utf-8-sig").splitlines():
        entry, origin, caller, site, operand, target, token, method, action = line.split("\t")
        expected = "Twin.dll" if entry == "NestedFields::TwinCast" else "Cells.dll"
        if images[origin] != "Cases.dll" or images[target] != expected:
            raise ValueError(f"Unexpected dispatch image for {entry}")
        edge = (entry, origin, caller, site, operand, target, token, method)
        if action == "enter":
            if not token.startswith("06") or not operand.startswith("0A"):
                raise ValueError(f"Expected a MemberRef and concrete MethodDef in {line}")
            stack.append(edge)
            calls[method] += 1
        elif action != "return" or not stack or stack.pop() != edge:
            raise ValueError(f"Unmatched return in {line}")
    if stack or calls != {
        "Shared.Cell`1::.ctor": 160, "Shared.Cell`1::Read": 130,
        "Shared.Cell`1::Write": 35, "Shared.Cell`1::Choose": 5,
        "Shared.Cell`1::Assign": 5, "Shared.Frame`1::.ctor": 5,
        "Shared.Frame`1::Exchange": 5,
    }:
        raise ValueError(f"Unexpected managed calls {calls}")


def check_rejection(proc, reference, label):
    private = label == "private"
    expected = ["PASS NestedFields::Control 5", "NovaCLR priority methods=2 rows=10 exceptions=0"]
    if private:
        expected = ["PASS NestedFields::Methods 5", expected[0],
                    "NovaCLR priority methods=3 rows=15 exceptions=0"]
    errors = proc.stderr.decode().splitlines()
    if proc.returncode != 1 or proc.stdout.decode().splitlines() != expected or len(errors) != 10:
        raise ValueError(f"Unexpected {label} rejection or recovery")
    status = 3 if private else 5
    reason = "IL_000C: inaccessible imported field" if private else "IL_0001: unsupported IL opcode"
    for index, (x, wanted) in enumerate(zip(INPUTS, reference.split("\t")[2:], strict=True)):
        sentinel = 2**31 - 1 if int(wanted) == -(2**31) else -(2**31)
        message = f"NestedFields::Direct input={x} expected={wanted} actual={sentinel} status={status}"
        location = f"  invoke: 0x06000004 {reason} [Cases.dll!NestedFields.Direct]"
        if errors[2 * index:2 * index + 2] != [message, location]:
            raise ValueError(f"Unexpected {label} failure for input {x}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    work = args.output.resolve()
    work.mkdir(parents=True)
    (work / "private").mkdir()
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    ref = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / RUNTIME / "ref/net10.0"
    env = dict(os.environ, DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1")

    def run(label, *cmd, reject=None):
        proc = subprocess.run(cmd, cwd=work, env=env, timeout=180, capture_output=True)
        (work / (label + ".out")).write_bytes(proc.stdout)
        (work / (label + ".err")).write_bytes(proc.stderr)
        if reject:
            check_rejection(proc, reject, label)
            return
        if proc.returncode or proc.stderr:
            raise RuntimeError(f"{label} exit {proc.returncode}, inspect {work}/{label}.err")
        return proc.stdout.decode("utf-8").splitlines()

    flags = [dotnet, compiler, "/nostdlib+", "/nologo", "/optimize+", "/deterministic+",
             "/langversion:14", f"/reference:{ref}/System.Runtime.dll",
             f"/reference:{ref}/System.Console.dll"]
    for image in ("Cells", "Twin"):
        run("build-" + image, *flags, "/target:library", f"/out:{image}.dll", HERE / "Cells.cs")
    run("build-private", *flags, "/target:library", "/define:HIDDEN", "/out:private/Cells.dll",
        HERE / "Cells.cs")
    run("build-Cases", *flags, "/target:exe", "/reference:Cells.dll", "/reference:Twin=Twin.dll",
        "/out:Cases.dll", HERE / "Cases.cs")
    (work / "Cases.runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App",'
        '"version":"' + RUNTIME + '"},"rollForward":"Disable"}}', encoding="ascii")
    data = run("reference", dotnet, "--fx-version", RUNTIME, "Cases.dll")
    for name, row in zip(ENTRIES, data, strict=True):
        owner, method, *values = row.split("\t")
        if owner != "NestedFields" or method != name or len(values) != 5:
            raise ValueError(row)
        if any(not -(2**31) <= int(value) < 2**31 for value in values):
            raise ValueError(row)
    (work / "cases.tsv").write_text("\n".join(data) + "\n", encoding="ascii")
    expected = [f"PASS NestedFields::{name} 5" for name in ENTRIES]
    expected.append(f"NovaCLR priority methods={len(data)} rows={len(data) * 5} exceptions=0")
    for mode, host in [("plain", args.plain), ("trace", args.native), ("audit", args.audit)]:
        if not host:
            continue
        events = None
        for order, images in enumerate([("Cells.dll", "Twin.dll"), ("Twin.dll", "Cells.dll")]):
            prefix = f"{mode}-{order}"
            output = [] if mode == "plain" else [prefix + "-trace.tsv"]
            if mode == "audit":
                output.append(prefix + "-managed.tsv")
            loads = [item for lib in images for item in ("--load", lib)]
            if run(prefix, host.resolve(strict=True), *loads, "Cases.dll", "cases.tsv", *output) != expected:
                raise ValueError(f"Unexpected NovaCLR results in {work}/{prefix}.out")
            current = [(work / file).read_bytes() for file in output]
            if not all(current) or (events is not None and events != current):
                raise ValueError(f"Missing or inconsistent events in {prefix}")
            events = current
            if mode == "audit":
                check_managed(work, work / output[-1])
        print(mode, len(data) * 5, "comparisons per load order, both orders passed")

    rows = dict(zip(ENTRIES, data, strict=True))
    for label in ("private", "missing"):
        loads = ["--load", "Twin.dll"]
        names = ["Direct", "Control"]
        if label == "private":
            loads.extend(["--load", "private/Cells.dll"])
            names.insert(1, "Methods")
        sample = label + ".tsv"
        (work / sample).write_text("".join(rows[key] + "\n" for key in names), encoding="ascii")
        run(label, args.plain.resolve(strict=True), *loads, "Cases.dll", sample,
            reject=rows["Direct"])
    print("plain field and assembly checks passed, 10 rejections and 15 recoveries")


if __name__ == "__main__":
    main()
