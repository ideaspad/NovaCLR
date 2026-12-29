"""Exercise short/long GCHandle roots on an independent .NET 10 fixture."""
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
    shutil.copyfile(Path(__file__).with_name("WeakGcHandles.cs"), work / "WeakGcHandles.cs")
    (work / "WeakGcHandles.csproj").write_text("""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14</LangVersion>
    <DebugType>none</DebugType>
    <PathMap>$(MSBuildProjectDirectory)=/_/weak-gc-handles</PathMap>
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
foreach (var method in typeof(WeakGcHandleCases).GetMethods(BindingFlags.Static | BindingFlags.Public))
{
    var action = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"WeakGcHandleCases\t{method.Name}\t" + string.Join("\t", inputs.Select(action)));
}
""", encoding="utf-8")
    run(work, "dotnet", "build", "WeakGcHandles.csproj", "-c", "Release", "--nologo",
        "-m:1", "-p:NuGetAudit=false")
    dll = work / "bin/Release/net10.0/WeakGcHandles.dll"
    rows = run(work, "dotnet", "--fx-version", "10.0.14", dll)
    required = {"BoxedExpiry": 15, "CookieAndStrongRoot": 7, "Resurrection": 7,
                "InvalidOperations": 31, "WeakObservers": 31, "ReuseAfterCollection": 0}
    inputs = (0, 1, -1, -(2 ** 31), 2 ** 31 - 1)
    names = []
    for row in rows:
        owner, name, *values = row.split("\t")
        if (owner != "WeakGcHandleCases" or name not in required or
                values != [str(x ^ required[name]) for x in inputs]):
            raise ValueError(f"Unexpected .NET behavior: {row}")
        names.append(name)
    if set(names) != set(required) or len(names) != len(required):
        raise ValueError("Missing or duplicated GC handle case")
    cases = work / "cases.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    print("WeakGcHandles.dll SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    return dll, cases, names


def verify_trace(trace, names):
    observed = set()
    writes = []
    for row in trace.read_text(encoding="utf-8").splitlines():
        caller, site, opcode, field, entry, _ = row.split("\t")
        observed.add(entry)
        if caller == "WeakFinalizerProbe::Finalize" and opcode == "80":
            if entry != "WeakGcHandleCases::Resurrection":
                raise ValueError(f"Finalizer ran under unexpected entry: {row}")
            writes.append((site, field))
    # The overriding method increments Runs and then publishes Saved, once
    # per input. Do not hard-code field tokens or instruction offsets.
    if (observed != {f"WeakGcHandleCases::{name}" for name in names} or len(writes) != 10 or
            writes != writes[:2] * 5 or writes[0][1] == writes[1][1]):
        raise ValueError(f"Incomplete execution or repeated finalization: {observed} {writes}")


def verify_rejections(work, host, dll):
    errors = {"StaleCookie": "stale or foreign GC handle",
              "ForeignCookie": "stale or foreign GC handle",
              "Pinned": "unsupported pinned GC handle"}
    cases = work / "reject.tsv"
    cases.write_text("".join(f"RejectedHandleCases\t{name}" + "\t0" * 5 + "\n" for name in errors),
                     encoding="ascii")
    result = subprocess.run([host, dll, cases], cwd=work, capture_output=True, timeout=90)
    stderr = result.stderr.decode("utf-8").splitlines()
    stdout = result.stdout.decode("utf-8").splitlines()
    if (result.returncode != 1 or "sentinel overwritten" in str(stderr) or
            stdout != [f"NovaCLR priority methods={len(errors)} rows={len(errors) * 5} exceptions=0"]):
        raise ValueError(f"Expected clean rejections from {host}: {stdout} {stderr}")
    for name, error in errors.items():
        failures = [s for s in stderr if s.startswith(f"RejectedHandleCases::{name} input=")]
        diagnostics = [s for s in stderr if error in s and f"!RejectedHandleCases.{name}]" in s]
        if (len(failures) != 5 or not all(s.endswith(" status=5") for s in failures) or
                len(diagnostics) != 5):
            raise ValueError(f"Unexpected rejection of {name} by {host}: {stderr}")


def verify(work, plain, traced):
    dll, cases, names = prepare(work)
    expected = [f"PASS WeakGcHandleCases::{method} 5" for method in names]
    expected.append(f"NovaCLR priority methods={len(names)} rows={len(names) * 5} exceptions=0")
    trace = work / "dispatch.tsv"
    for host, extra in ((plain, []), (traced, [trace])):
        actual = run(work, host, dll, cases, *extra)
        if actual != expected:
            raise ValueError(f"Unexpected host output from {host}: {actual}")
        verify_rejections(work, host, dll)
    verify_trace(trace, names)
    print(*expected, sep="\n")
    print("Both hosts rejected 15 invalid or unsupported GC handle calls each")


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
        directory = Path(tempfile.mkdtemp(prefix="novaclr-weak-gc-handles-")).resolve()
    try:
        verify(directory, options.plain.resolve(strict=True), options.native.resolve(strict=True))
    except Exception:
        print("Retained evidence in", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
