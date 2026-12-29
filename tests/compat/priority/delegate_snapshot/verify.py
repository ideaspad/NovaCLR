"""Compare event snapshots across GC in two NovaCLR hosts and a .NET 10 oracle."""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile


def run(work, *command):
    result = subprocess.run(command, cwd=work, stdout=subprocess.PIPE, timeout=180, check=True)
    return result.stdout.decode("utf-8").splitlines()


def verify(work, plain, traced):
    shutil.copyfile(Path(__file__).with_name("DelegateSnapshot.cs"), work / "DelegateSnapshot.cs")
    (work / "Snapshots.csproj").write_text("""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14</LangVersion>
    <DebugType>none</DebugType>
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
foreach (var method in typeof(DelegateSnapshotCases).GetMethods(BindingFlags.Static | BindingFlags.Public))
{
    if (method.Name is nameof(DelegateSnapshotCases.SuspendedSpan)
        or nameof(DelegateSnapshotCases.ReentrantSnapshot) or nameof(DelegateSnapshotCases.MutatingThrow))
    {
        var locals = method.GetMethodBody()!.LocalVariables.Select(local => local.LocalType);
        if (!locals.Contains(typeof(ReadOnlySpan<Delegate>)) || locals.Contains(typeof(Delegate[])))
            throw new InvalidOperationException("Expected a span local without an array local");
    }
    if (method.Name == nameof(DelegateSnapshotCases.ReceiverAliases))
    {
        var locals = method.GetMethodBody()!.LocalVariables.Select(local => local.LocalType);
        if (!locals.Contains(typeof(ReadOnlySpan<Delegate>)) ||
            !locals.Contains(typeof(Span<char>).MakeByRefType()) ||
            !locals.Contains(typeof(ReadOnlySpan<char>).MakeByRefType()))
            throw new InvalidOperationException("Expected a delegate span and both character receiver aliases");
    }
    var action = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"DelegateSnapshotCases\t{method.Name}\t" + string.Join("\t", inputs.Select(action)));
}
""", encoding="utf-8")
    run(work, "dotnet", "build", "Snapshots.csproj", "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    dll = work / "bin/Release/net10.0/Snapshots.dll"
    rows = run(work, "dotnet", "--fx-version", "10.0.14", dll)
    names = [line.split("\t")[1] for line in rows]
    required = {"AfterRemoval", "MutatedArray", "ClearedSlot", "SuspendedSpan", "MixedSpan",
                "ReceiverAliases", "ReentrantSnapshot", "MutatingThrow"}
    if len(rows) != len(required) or set(names) != required or any(len(line.split("\t")) != 7 for line in rows):
        raise ValueError("Incomplete delegate snapshot oracle")
    cases = work / "cases.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    trace = work / "dispatch.tsv"
    expected = [f"PASS DelegateSnapshotCases::{name} 5" for name in names]
    expected.append("NovaCLR priority methods=8 rows=40 exceptions=0")
    if run(work, plain, dll, cases) != expected or run(work, traced, dll, cases, trace) != expected:
        raise ValueError("Delegate snapshot result mismatch")
    verify_trace(trace)
    print(expected[-1])


def verify_trace(trace):
    # Each callback updates total once. Check that write and each accessor
    # store in order, including the nested dispatch before the original tail.
    markers = {
        ("DelegateSnapshotCases+Publisher::add_Changed", "7D"): "add",
        ("DelegateSnapshotCases+Publisher::remove_Changed", "7D"): "remove",
        ("DelegateSnapshotCases+Publisher::Replace", "80"): "replace",
        ("DelegateSnapshotCases+Receiver::Record", "80"): "record",
        ("DelegateSnapshotCases::Collect", "28"): "gc",
    }
    # Each input resets total. MutatingThrow also writes it in the catch.
    setup = ["entry_store"] + ["add"] * 4
    change = ["replace", "remove", "add", "gc", "record"]
    tail = ["record"] * 3
    expected_steps = {
        "DelegateSnapshotCases::ReentrantSnapshot":
            setup + change + tail + ["record", "gc"] + change + tail + ["record"],
        "DelegateSnapshotCases::MutatingThrow":
            setup + change + ["entry_store", "gc", "record"] + change + tail,
    }
    observed = {entry: [] for entry in expected_steps}
    collections = []
    for line in trace.read_text(encoding="utf-8").splitlines():
        caller, _, opcode, _, entry, _ = line.split("\t")
        if caller == "DelegateSnapshotCases::Collect" and opcode == "28":
            collections.append(entry)
        if entry in observed:
            if caller == entry and opcode == "80":
                observed[entry].append("entry_store")
            elif (caller, opcode) in markers:
                observed[entry].append(markers[caller, opcode])
    for entry, steps in expected_steps.items():
        if observed[entry] != steps * 5:
            raise ValueError(f"Unexpected subscription or invocation order for {entry}: {observed[entry]}")
    for name in ("SuspendedSpan", "MixedSpan", "ReceiverAliases"):
        if collections.count(f"DelegateSnapshotCases::{name}") != 5:
            raise ValueError(f"Missing nested GC calls for {name}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--native", required=True, type=Path)
    args = parser.parse_args()
    directory = Path(tempfile.mkdtemp(prefix="novaclr-delegate-snapshot-")).resolve()
    try:
        verify(directory, args.plain.resolve(strict=True), args.native.resolve(strict=True))
    except Exception:
        print("Retained evidence in", directory)
        raise
    shutil.rmtree(directory)

