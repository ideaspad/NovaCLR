"""Compare weak delegate identity, event fields and callback lifetime with the .NET 10 reference."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


INPUTS = (0, 1, -1, -(1 << 31), (1 << 31) - 1)
EXPECTED = {
    "SharedSlot": lambda x: x + 73,
    "CloneOnly": lambda x: x + 41,
    "Multicast": lambda x: 3 * x + 187,
    "Generic": lambda x: 2 * x + 82,
    "Closures": lambda x: x + 41,
    "CallbackBoundary": lambda x: 3 * x + 163,
    "Orphan": lambda x: x ^ 255,
    "SnapshotRelease": lambda x: 2 * x + 114,
    "CopyPublisher": lambda x: x + 41,
    "DistinctMulticast": lambda x: 2 * x + 114,
    "CloneOfClone": lambda x: (4 * x + 228) ^ 1,
    "WeakHandle": lambda x: x + 73,
    "Named": lambda x: 2 * x + 146,
    "StaticAlias": lambda x: x + 41,
    "Rebind": lambda x: x + 41,
    "StorePublisher": lambda x: x + 41,
    "ReopenPublisher": lambda x: x + 41,
    "OutputSlot": lambda x: 3 * x + 155,
}


def signed(value):
    return (value + (1 << 31)) % (1 << 32) - (1 << 31)


def run(work, name, *command, code=0, env=None):
    result = subprocess.run(command, cwd=work, capture_output=True, timeout=300, env=env)
    (work / f"{name}.out").write_bytes(result.stdout)
    (work / f"{name}.err").write_bytes(result.stderr)
    if result.returncode != code:
        raise RuntimeError(f"{name} returned {result.returncode}, expected {code}. See {work}.")
    return result.stdout.decode("utf-8").splitlines(), result.stderr.decode("utf-8").splitlines()


def build(work):
    for file in ("WeakEventCases.cs", "Oracle.cs"):
        shutil.copyfile(Path(__file__).with_name(file), work / file)
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="ascii")
    (work / "Events.csproj").write_text("""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14</LangVersion>
    <DebugType>none</DebugType>
    <PathMap>$(MSBuildProjectDirectory)=/_/weak-events</PathMap>
  </PropertyGroup>
</Project>
""", encoding="utf-8")
    run(work, "build", "dotnet", "build", "Events.csproj", "-c", "Release", "--nologo", "-m:1",
        "-p:NuGetAudit=false", "-p:UseSharedCompilation=false")
    dll = work / "bin/Release/net10.0/Events.dll"
    # A temporary kept by one JIT tier is not a portable GC boundary.
    command = ["dotnet", "--fx-version", "10.0.14", dll]
    lines, _ = run(work, "reference", *command)
    optimized, _ = run(work, "optimized", *command, env=dict(os.environ, DOTNET_TieredCompilation="0"))
    if lines != optimized:
        raise ValueError("Reference depends on local variable lifetimes")
    rows = {}
    for line in lines:
        owner, name, *values = line.split("\t")
        if owner != "WeakEventCases" or name in rows or name not in EXPECTED:
            raise ValueError(f"Unexpected oracle row {line}")
        if [int(v) for v in values] != [signed(EXPECTED[name](x)) for x in INPUTS]:
            raise ValueError(f"Oracle disagrees with independent check for {name}")
        rows[name] = line
    if list(rows) != list(EXPECTED):
        raise ValueError("Incomplete event fixture")
    (work / "cases.tsv").write_text("\n".join(rows.values()) + "\n", encoding="ascii")
    return dll, rows


def check_trace(path):
    # The first listener detaches itself, collects, and completes. Its
    # successor runs once in the active snapshot and once on the next fire.
    markers = {
        ("WeakEventCases+Publisher::add_Changed", "7C"): "add",
        ("WeakEventCases+Publisher::remove_Changed", "7C"): "remove",
        ("WeakEventCases+Publisher::Store", "7D"): "store",
        ("WeakEventCases+Publisher::Drop", "7D"): "drop",
        ("WeakEventCases+Publisher::Clear", "7D"): "clear",
        ("WeakEventCases+Listener::Detach", "28"): "collect",
        ("WeakEventCases+Listener::Detach", "80"): "detach",
        ("WeakEventCases+Listener::Tail", "80"): "tail",
        ("WeakEventCases+Listener::Add", "80"): "record",
    }
    expected = {
        "CallbackBoundary": ["add", "add", "remove", "collect", "detach", "tail", "tail"],
        "SharedSlot": ["add", "store", "remove", "drop", "tail"],
        "SnapshotRelease": ["add", "add", "clear", "record", "tail"],
        "ReopenPublisher": ["record", "clear", "add"],
        "Generic": ["add", "record", "record"],
    }
    events = {name: [] for name in expected}
    for row in path.read_text(encoding="utf-8").splitlines():
        method, _, op, _, target, _ = row.split("\t")
        entry = target.removeprefix("WeakEventCases::")
        if entry in events and (method, op) in markers:
            events[entry].append(markers[method, op])
    for entry, steps in expected.items():
        if events[entry] != steps * len(INPUTS):
            raise ValueError(f"Unexpected dispatch order for {entry}: {events[entry]}")


def wrong_slot_images(work, dll):
    # Redirect just the output of TryGetTarget. All method, type and field
    # signatures are unchanged. Both alternate variables are real locals.
    body, output, named, base = (work / "slots.txt").read_text(encoding="utf-8").splitlines()
    body = bytes.fromhex(body)
    original = dll.read_bytes()
    address = bytes([0x12, int(output)])
    if original.count(body) != 1 or body.count(address) != 1:
        raise ValueError("Expected a unique OutputSlot body and one ldloca.s for the output")
    index = original.index(body) + body.index(address) + 1
    for name, wrong in (("Notice", named), ("Object", base)):
        mutated = bytearray(original)
        mutated[index] = int(wrong)
        image = work / f"{name}.dll"
        image.write_bytes(mutated)
        yield name, image


def verify(work, plain, traced, dll, rows):
    if plain.samefile(traced):
        raise ValueError("Separate plain and traced executables are required")
    trace = work / "dispatch.tsv"
    expected = [f"PASS WeakEventCases::{name} 5" for name in rows]
    expected.append(f"NovaCLR priority methods={len(rows)} rows={5 * len(rows)} exceptions=0")
    hosts = [("plain", plain), ("audit", traced)]
    for label, host in hosts:
        args = [trace] if host == traced else []
        lines, errors = run(work, label, host, dll, work / "cases.tsv", *args)
        if errors or lines != expected:
            raise ValueError(f"Positive weak event checks failed in {label}")
    check_trace(trace)

    rejected = work / "rejected.tsv"
    rejected.write_text(rows["OutputSlot"] + "\n" + rows["Named"] + "\n", encoding="ascii")
    for name, image in wrong_slot_images(work, dll):
        for label, host in hosts:
            args = [work / f"{name}.tsv"] if host == traced else []
            out, errors = run(work, f"{label}-{name}", host, image, rejected, *args, code=1)
            refused = [line for line in errors if line.startswith("WeakEventCases::")]
            want = [f"WeakEventCases::OutputSlot input={x} expected={signed(EXPECTED['OutputSlot'](x))} "
                    "actual=-2147483648 status=3" for x in INPUTS]
            recovery = ["PASS WeakEventCases::Named 5", "NovaCLR priority methods=2 rows=10 exceptions=0"]
            if refused != want or out != recovery:
                raise ValueError(f"Invalid rejection, sentinel or recovery for {label}-{name}")
            if host == traced:
                actual = args[0].read_text(encoding="utf-8")
                if "WeakEventCases::OutputSlot" in actual or "WeakEventCases::Named" not in actual:
                    raise ValueError(f"Unexpected dispatch for {name}")
    print(expected[-1])
    print("Each host rejected 10 wrong output slots and passed 10 follow-up invocations")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-weak-event-targets-")).resolve()
    try:
        verify(work, args.plain.resolve(strict=True), args.native.resolve(strict=True), *build(work))
    except Exception:
        print("Retained evidence in", work)
        raise
    if not args.output:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
