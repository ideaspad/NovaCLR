"""Run the same C# 14 interface inheritance cases on .NET 10.0.14 and NovaCLR."""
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
ENTRIES = ("Covariant", "Contravariant", "Diamond", "NumericExact", "InvariantExact",
           "Identity", "NamedArguments", "WrongAssembly")


def check_managed(work, trace):
    images = {hashlib.sha256(path.read_bytes()).hexdigest(): path.name for path in work.glob("*.dll")}
    calls = Counter()
    for line in trace.read_text(encoding="utf-8-sig").splitlines():
        entry, source, _, _, _, target, _, method, action = line.split("\t")
        if images[source] == "Twin.dll" or images[target] == "Twin.dll":
            raise ValueError(f"Wrong image selected by {entry}")
        if action == "enter":
            calls[images[target], method] += 1
    expected = {
        ("Extensions.dll", "Branches.TextFilter::Read"): 10,
        ("Extensions.dll", "Branches.TextFilter::Count"): 15,
        ("Extensions.dll", "Branches.TextFilter::Accept"): 15,
        ("Contracts.dll", "Store.Child::.ctor"): 5,
    }
    for key, count in expected.items():
        if calls[key] != count:
            raise ValueError(f"Unexpected managed transfers for {key}: {calls[key]}")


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

    def run(label, *cmd):
        proc = subprocess.run(cmd, cwd=work, env=env, timeout=180, capture_output=True)
        (work / (label + ".out")).write_bytes(proc.stdout)
        (work / (label + ".err")).write_bytes(proc.stderr)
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
    build("Extensions", "Extensions", "Contracts")
    build("Cases", "Cases", "Contracts", "Twin=Twin", "Extensions")
    (work / "Cases.runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App",'
        '"version":"' + RUNTIME + '"},"rollForward":"Disable"}}', encoding="ascii")
    data = run("reference", dotnet, "--fx-version", RUNTIME, "Cases.dll")
    for name, row in zip(ENTRIES, data, strict=True):
        owner, method, *values = row.split("\t")
        if owner != "BranchTests" or method != name or len(values) != 5:
            raise ValueError(row)
        if any(not -(2**31) <= int(value) < 2**31 for value in values):
            raise ValueError(row)
    (work / "cases.tsv").write_text("\n".join(data) + "\n", encoding="ascii")
    expected = [f"PASS BranchTests::{name} 5" for name in ENTRIES]
    expected.append(f"NovaCLR priority methods={len(data)} rows={len(data) * 5} exceptions=0")
    for mode, host in [("plain", args.plain), ("trace", args.native), ("audit", args.audit)]:
        if not host:
            continue
        images = ["Contracts.dll", "Extensions.dll", "Twin.dll"]
        events = None
        for order, libraries in enumerate([images, images[::-1]]):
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


if __name__ == "__main__":
    main()
