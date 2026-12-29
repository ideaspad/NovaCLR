"""Validate exception-owned GC references against a separate .NET 10.0.14 run."""
import argparse
from collections import Counter
from hashlib import sha256
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
METHODS = {
    "Operand", "Table", "Nested", "Dispatch", "Cyclic", "Vector", "Search", "Reject", "Local",
    "Field", "KeyReference", "FailedTask", "Event", "Unhandled", "TaskEvent", "Children", "Handler",
    "Cleanup", "Replace", "Depth", "UntypedTrace", "TwoCleanups", "DispatchThrow",
}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def run(work, *args):
    env = {key: value for key, value in os.environ.items() if key.upper() not in {"LIB", "PLATFORM"}}
    process = subprocess.run(args, cwd=work, capture_output=True, env=env, timeout=360)
    if process.returncode:
        raise RuntimeError(f"{args[0]} returned {process.returncode}\n" +
                           (process.stdout + process.stderr).decode("utf-8", errors="replace"))
    return process.stdout.decode("utf-8").splitlines()


def prepare(work):
    sdk, = run(work, "dotnet", "--version")
    require(sdk.startswith("10."), f"Requires .NET 10 SDK, got {sdk}")
    print("SDK", sdk, flush=True)
    for source in ("Held.cs", "Program.cs"):
        shutil.copyfile(HERE / source, work / source)
    (work / "Cases.csproj").write_text("""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14</LangVersion>
    <OutputType>Exe</OutputType>
    <DebugType>none</DebugType>
  </PropertyGroup>
</Project>""", encoding="utf-8")
    run(work, "dotnet", "build", "Cases.csproj", "-c", "Release", "-m:1",
        "-p:NuGetAudit=false", "--disable-build-servers", "--nologo")
    return work / "bin/Release/net10.0/Cases.dll"


def oracle(work, image):
    lines = run(work, "dotnet", "--fx-version", "10.0.14", image)
    names = []
    for line in lines:
        owner, name, *numbers = line.split("\t")
        require(owner == "Held" and len(numbers) == 5, line)
        require(all(-(2**31) <= int(n) < 2**31 for n in numbers), line)
        names.append(name)
    require(set(names) == METHODS and len(names) == len(METHODS), "Missing or duplicate reference rows")
    trace = (work / "stacks.txt").read_text(encoding="utf-8-sig").splitlines()
    require(trace == ["   at Held.Raise(WeakReference`1 weak, Int32 x)",
                      "   at Held.Save(WeakReference`1 weak, Int32 x)",
                      "   at Held.Report(WeakReference witness)"], trace)
    cases = work / "cases.tsv"
    cases.write_text("\n".join(lines) + "\n", encoding="ascii")
    expected = [f"PASS Held::{name} 5" for name in names]
    expected.append(f"NovaCLR priority methods={len(names)} rows={5 * len(names)} exceptions=0")
    print("Cases.dll SHA256", sha256(image.read_bytes()).hexdigest(), flush=True)
    return cases, expected


def check_events(raw, managed):
    sys.path.insert(0, str(HERE.parents[2] / "tools/compat/bcl_audit"))
    from linked_events import parse_events

    records = [row.split("\t") for row in managed.read_text(encoding="utf-8").splitlines()]
    list(parse_events(records))
    markers, visits = Counter(), Counter()
    for line in raw.read_text(encoding="utf-8").splitlines():
        frame, il, opcode, _, entry, _ = line.split("\t")
        if opcode != "28":
            continue
        if frame == "Held::Mark":
            markers[entry] += 1
        if frame == "Held::Visit" and il == "IL_0000":
            visits[entry] += 1
    require(markers == {"Held::Search": 25, "Held::Cleanup": 20, "Held::Reject": 15,
                        "Held::TwoCleanups": 15}, f"Unexpected filter and cleanup calls {markers}")
    require(visits == {"Held::Handler": 10}, f"Missing collection inside aggregate handler {visits}")
    print("PASS 75 filter and cleanup observations, 10 aggregate handler collections")


def verify(work, image, plain, audit, workers):
    cases, expected = oracle(work, image)
    raw, managed = work / "raw.tsv", work / "managed.tsv"
    for host, extra in ((plain, []), (audit, [raw, managed])):
        result = run(work, host, image, cases, *extra)
        require(result == expected, f"Unexpected {host.name} result {result}")
        print(host.name, result[-1], flush=True)
    check_events(raw, managed)
    if workers:
        reference = (work / "worker.tsv").read_text(encoding="utf-8-sig").splitlines()
        require(len(reference) == 23 and reference.count("id\t1") == 4, reference)
        actual = run(work, workers, image)
        (work / "worker-native.tsv").write_text("\n".join(actual) + "\n", encoding="ascii")
        require(actual == reference, f"Thread trace differs {actual}")
        print("PASS 23 observations on joined workers and owner, GC release and budget recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("plain", "audit"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--workers", type=Path, help="private native thread and budget checks")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    folder = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="novaclr-exception-roots-"))
    if args.output:
        folder.mkdir(parents=True)
    try:
        verify(folder, prepare(folder), args.plain.resolve(strict=True), args.audit.resolve(strict=True),
               args.workers.resolve(strict=True) if args.workers else None)
    except Exception:
        print("Retained evidence in", folder)
        raise
    if not args.output:
        shutil.rmtree(folder)
