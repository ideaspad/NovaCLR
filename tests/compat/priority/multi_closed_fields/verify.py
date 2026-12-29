"""Check H<G<T>> when H and G come from independent application assemblies."""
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
ENTRIES = ("Control", "Inner", "Direct", "Methods", "Returned", "Identity",
           "TwinCast", "Vector", "Save", "Restore", "Reverse", "SideBySide")
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
IMAGES = ("Nodes.dll", "Links.dll", "Twin.dll")
METHOD_DEFS = {
    f"Grid.{owner}`1::{method}": f"06{rid:06X}"
    for owner, methods in (
        ("Link", (".ctor", "Current", "Put", "Peek", "Exchange")),
        ("Node", (".ctor", "Get", "Set")),
    ) for rid, method in enumerate(methods, 1)
}


def check_managed(work, trace):
    images = {hashlib.sha256(path.read_bytes()).hexdigest(): path.name for path in work.glob("*.dll")}
    calls, siblings = Counter(), Counter()
    stack = []
    targets = {}
    for line in trace.read_text(encoding="utf-8-sig").splitlines():
        entry, origin, caller, site, operand, target, token, method, action = line.split("\t")
        image = images[target]
        if images[origin] != "Cases.dll" or METHOD_DEFS.get(method) != token or not operand.startswith("0A"):
            raise ValueError(f"Unexpected managed edge {line}")
        if targets.setdefault(operand, (target, token)) != (target, token):
            raise ValueError(f"Inconsistent MemberRef resolution {line}")
        if method.startswith("Grid.Link`1::"):
            expected = ("Links.dll",)
        elif entry == "Graph::TwinCast":
            expected = ("Twin.dll",)
        elif entry == "Graph::SideBySide":
            expected = ("Nodes.dll", "Twin.dll")
        else:
            expected = ("Nodes.dll",)
        if image not in expected:
            raise ValueError(f"Unexpected dispatch from {entry} to {image}")
        edge = (entry, origin, caller, site, operand, target, token, method)
        if action == "enter":
            stack.append(edge)
            calls[method] += 1
            if entry == "Graph::SideBySide" and image != "Links.dll":
                siblings[image, method] += 1
        elif action != "return" or not stack or stack.pop() != edge:
            raise ValueError(f"Unmatched return in {line}")
    if stack or calls != {
        "Grid.Node`1::.ctor": 75, "Grid.Node`1::Get": 70, "Grid.Node`1::Set": 15,
        "Grid.Link`1::.ctor": 50, "Grid.Link`1::Current": 40,
        "Grid.Link`1::Exchange": 15, "Grid.Link`1::Peek": 45, "Grid.Link`1::Put": 25,
    }:
        raise ValueError(f"Unexpected managed calls {calls}")
    if siblings != {
        ("Nodes.dll", "Grid.Node`1::.ctor"): 5, ("Twin.dll", "Grid.Node`1::.ctor"): 5,
        ("Nodes.dll", "Grid.Node`1::Get"): 5, ("Twin.dll", "Grid.Node`1::Get"): 5,
        ("Twin.dll", "Grid.Node`1::Set"): 5,
    }:
        raise ValueError(f"Unexpected sibling bindings {siblings}")


def check_rejection(proc, label, reference, recovery):
    expected = [f"PASS Graph::{method} 5" for method in recovery]
    count = len(recovery) + 1
    expected.append(f"NovaCLR priority methods={count} rows={5 * count} exceptions=0")
    errors = proc.stderr.decode().splitlines()
    if proc.returncode != 1 or proc.stdout.decode().splitlines() != expected or len(errors) != 10:
        raise ValueError(f"Unexpected {label} rejection or recovery")
    status = 3 if label == "private" else 5
    reason = ("IL_0015: inaccessible imported field" if label == "private" else
              "IL_0000: unsupported method, sections or locals")
    for index, (x, wanted) in enumerate(zip(INPUTS, reference.split("\t")[2:], strict=True)):
        sentinel = 2**31 - 1 if int(wanted) == -(2**31) else -(2**31)
        message = f"Graph::Direct input={x} expected={wanted} actual={sentinel} status={status}"
        location = f"  invoke: 0x06000003 {reason} [Cases.dll!Graph.Direct]"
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
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    ref = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / RUNTIME / "ref/net10.0"
    env = dict(os.environ, DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1")

    def run(label, *cmd, reject=None):
        proc = subprocess.run(cmd, cwd=work, env=env, timeout=180, capture_output=True)
        (work / (label + ".out")).write_bytes(proc.stdout)
        (work / (label + ".err")).write_bytes(proc.stderr)
        if reject:
            check_rejection(proc, label, *reject)
            return
        if proc.returncode or proc.stderr:
            raise RuntimeError(f"{label} exit {proc.returncode}, inspect {work}/{label}.err")
        return proc.stdout.decode("utf-8").splitlines()

    flags = [dotnet, compiler, "/nostdlib+", "/nologo", "/optimize+", "/deterministic+",
             "/langversion:14", f"/reference:{ref}/System.Runtime.dll",
             f"/reference:{ref}/System.Console.dll"]
    for image in IMAGES:
        source = "Links.cs" if image == "Links.dll" else "Nodes.cs"
        run("build-" + image, *flags, "/target:library", f"/out:{image}", HERE / source)
    for variant in ("private", "constrained"):
        (work / variant).mkdir()
        run("build-" + variant, *flags, "/target:library", "/define:" + variant.upper(),
            f"/out:{variant}/Links.dll", HERE / "Links.cs")
    run("build-Cases", *flags, "/target:exe", "/reference:Nodes.dll", "/reference:Links.dll",
        "/reference:Twin=Twin.dll", "/out:Cases.dll", HERE / "Cases.cs")
    (work / "Cases.runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App",'
        '"version":"' + RUNTIME + '"},"rollForward":"Disable"}}', encoding="ascii")
    data = run("reference", dotnet, "--fx-version", RUNTIME, "Cases.dll")
    for name, row in zip(ENTRIES, data, strict=True):
        owner, method, *values = row.split("\t")
        if owner != "Graph" or method != name or len(values) != 5:
            raise ValueError(row)
        if any(not -(2**31) <= int(value) < 2**31 for value in values):
            raise ValueError(row)
    (work / "cases.tsv").write_text("\n".join(data) + "\n", encoding="ascii")
    expected = [f"PASS Graph::{name} 5" for name in ENTRIES]
    expected.append(f"NovaCLR priority methods={len(data)} rows={len(data) * 5} exceptions=0")
    for mode, host in [("plain", args.plain), ("trace", args.native), ("audit", args.audit)]:
        if not host:
            continue
        events = None
        for order, images in enumerate((IMAGES, IMAGES[::-1])):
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
    for label, images, recovery in [
        ("private", ("Nodes.dll", "private/Links.dll", "Twin.dll"), ("Methods", "Inner", "Control")),
        ("constrained", ("Nodes.dll", "constrained/Links.dll", "Twin.dll"), ("Inner", "Control")),
        ("missing-links", ("Nodes.dll", "Twin.dll"), ("Inner", "Control")),
        ("missing-nodes", ("Links.dll", "Twin.dll"), ("Control",)),
    ]:
        loads = [item for lib in images for item in ("--load", lib)]
        sample = label + ".tsv"
        (work / sample).write_text("".join(rows[key] + "\n" for key in ("Direct", *recovery)),
                                   encoding="ascii")
        run(label, args.plain.resolve(strict=True), *loads, "Cases.dll", sample,
            reject=(rows["Direct"], recovery))
    print("plain negative checks passed, 20 rejections and 40 recoveries")


if __name__ == "__main__":
    main()
