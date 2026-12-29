"""Exercise typed WeakReference targets on an independent .NET 10 fixture."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def run(work, *args):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    result = subprocess.run(args, cwd=work, capture_output=True, env=env, timeout=180)
    if result.returncode:
        raise RuntimeError(f"{args[0]} returned {result.returncode}\n" +
                           (result.stdout + result.stderr).decode("utf-8", errors="replace"))
    return result.stdout.decode("utf-8").splitlines()


def prepare(work):
    shutil.copyfile(Path(__file__).with_name("WeakLocalTargets.cs"), work / "WeakLocalTargets.cs")
    (work / "WeakLocalTargets.csproj").write_text("""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14</LangVersion>
    <DebugType>none</DebugType>
    <PathMap>$(MSBuildProjectDirectory)=/_/weak-local-targets</PathMap>
  </PropertyGroup>
</Project>
""", encoding="utf-8")
    (work / "Program.cs").write_text(r"""
using System;
using System.Globalization;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
foreach (var method in typeof(WeakLocalCases).GetMethods(BindingFlags.Static | BindingFlags.Public))
{
    var action = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"WeakLocalCases\t{method.Name}\t" + string.Join("\t", inputs.Select(action)));
}
""", encoding="utf-8")
    run(work, "dotnet", "build", "WeakLocalTargets.csproj", "-c", "Release", "--nologo",
        "-m:1", "-p:NuGetAudit=false")
    dll = work / "bin/Release/net10.0/WeakLocalTargets.dll"
    rows = run(work, "dotnet", "--fx-version", "10.0.14", dll)
    required = {"RebindAfterExpiry": 7, "AliasAndArgument": 7, "ShortAndLong": 7,
                "WrapperTurnover": 0, "SoleOutputRoot": 3}
    inputs = (0, 1, -1, -(2 ** 31), 2 ** 31 - 1)
    names = []
    for row in rows:
        owner, name, *values = row.split("\t")
        if (owner != "WeakLocalCases" or name not in required or
                values != [str(x ^ required[name]) for x in inputs]):
            raise ValueError(f"Unexpected .NET behavior: {row}")
        names.append(name)
    if set(names) != set(required) or len(names) != len(required):
        raise ValueError("Missing or duplicated weak local target case")
    cases = work / "cases.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    print("WeakLocalTargets.dll SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    return dll, cases, names


def verify_trace(trace, names):
    observed = set()
    writes = []
    allocations = {}
    # The turnover case writes several hundred thousand events. Check
    # real newobj executions without retaining the full audit stream.
    with trace.open(encoding="utf-8") as stream:
        for row in stream:
            caller, site, opcode, field, entry, _ = row.split("\t")
            observed.add(entry)
            if caller == "WeakLocalCases::WrapperTurnover" and opcode == "73":
                allocations[site] = allocations.get(site, 0) + 1
            if caller == "SavedNode::Finalize" and opcode == "80":
                if entry != "WeakLocalCases::ShortAndLong":
                    raise ValueError(f"Finalizer ran under unexpected entry: {row}")
                writes.append((site, field))
    if max(allocations.values(), default=0) != 32 * 2048 * 5:
        raise ValueError(f"Missing temporary WeakReference allocations: {allocations}")
    # The overriding method increments Runs and then publishes Saved, once
    # per input. Do not hard-code field tokens or instruction offsets.
    if (observed != {f"WeakLocalCases::{name}" for name in names} or len(writes) != 10 or
            writes != writes[:2] * 5 or writes[0][1] == writes[1][1]):
        raise ValueError(f"Incomplete execution or repeated finalization: {observed} {writes}")


def verify(work, plain, traced):
    dll, cases, names = prepare(work)
    expected = [f"PASS WeakLocalCases::{method} 5" for method in names]
    expected.append(f"NovaCLR priority methods={len(names)} rows={len(names) * 5} exceptions=0")
    trace = work / "dispatch.tsv"
    for host, extra in ((plain, []), (traced, [trace])):
        actual = run(work, host, dll, cases, *extra)
        if actual != expected:
            raise ValueError(f"Unexpected host output from {host}: {actual}")
    verify_trace(trace, names)
    print(*expected, sep="\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    options = parser.parse_args()
    if options.output:
        directory = options.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-weak-local-targets-")).resolve()
    try:
        verify(directory, options.plain.resolve(strict=True), options.native.resolve(strict=True))
    except Exception:
        print("Retained evidence in", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
