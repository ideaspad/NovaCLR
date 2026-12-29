"""Compare event snapshots, weak targets and open virtual dispatch to .NET 10.0.14."""

import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile


ENTRIES = ("DetachAndCollect", "ThrowAndCollect", "NestedAndCollect", "DynamicNotification",
           "OpenVirtual", "DerivedOpen", "SaveOpen", "CallSaved", "StopOnFailure", "DynamicVirtual")
TYPE = "DelegateNotificationCases"
BOUNDARY = "DelegateNotificationBoundary"


def run(work, *command, expected_code=0):
    proc = subprocess.run(command, cwd=work, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          timeout=240, encoding="utf-8", errors="replace")
    if proc.returncode != expected_code:
        raise RuntimeError(f"{command[0]} exited {proc.returncode}\n{proc.stdout}")
    return proc.stdout.splitlines()


def prepare(work):
    shutil.copyfile(Path(__file__).with_name("DelegateNotifications.cs"), work / "DelegateNotifications.cs")
    (work / "Notifications.csproj").write_text("""<Project Sdk="Microsoft.NET.Sdk">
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
foreach (var type in new[] { typeof(DelegateNotificationCases), typeof(DelegateNotificationBoundary) })
{
    var methods = type.GetMethods(BindingFlags.Static | BindingFlags.Public);
    foreach (var method in methods.OrderBy(method => method.MetadataToken))
    {
        var invoke = method.CreateDelegate<Func<int, int>>();
        Console.WriteLine($"{type.Name}\t{method.Name}\t" + string.Join("\t", inputs.Select(invoke)));
    }
}
""", encoding="utf-8")
    run(work, "dotnet", "build", "Notifications.csproj", "-c", "Release", "--nologo", "-m:1",
        "-p:NuGetAudit=false", "--disable-build-servers")
    dll = work / "bin/Release/net10.0/Notifications.dll"
    lines = run(work, "dotnet", "--fx-version", "10.0.14", dll)
    expected = [(TYPE, name) for name in ENTRIES] + [(BOUNDARY, "HiddenCaller"), (BOUNDARY, "Recover")]
    if len(lines) != len(expected):
        raise ValueError("Incomplete reference")
    for (owner, name), line in zip(expected, lines):
        fields = line.split("\t")
        if fields[:2] != [owner, name] or len(fields) != 7 or len(set(fields[2:])) < 3:
            raise ValueError(f"Invalid reference for {name}: {line}")
    rows = work / "cases.tsv"
    rows.write_text("\n".join(lines[:-2]) + "\n", encoding="ascii")
    boundary = work / "boundary.tsv"
    boundary.write_text("\n".join(lines[-2:]) + "\n", encoding="ascii")
    return dll, rows, boundary


def verify_trace(path):
    # The oracle compares receiver-specific arithmetic and weak references.
    # Observe the store in each callback. Only the throwing dispatcher
    # constructs an exception. The trace records newobj but not throw.
    handlers = [f"{TYPE}+Dispatcher::Detach", f"{TYPE}+Recorder::Record"]
    calls = {f"{TYPE}+{name}::Apply": name for name in ("Root", "Middle", "Leaf", "Shadow", "Failing")}
    calls.update({handlers[0]: "detach", handlers[1]: "record", f"{TYPE}::Tail": "tail"})
    records = ["record"] * 3
    nested = ["detach", "detach", "throw"] + records * 2
    selected = {
        "DetachAndCollect": ["detach"] + records,
        "ThrowAndCollect": ["detach", "throw"] + records,
        "NestedAndCollect": nested,
        "DynamicNotification": nested,
        "OpenVirtual": ["Root", "Middle", "Leaf", "Leaf", "Middle"],
        "DerivedOpen": ["Leaf"],
        "SaveOpen": ["Root"],
        "CallSaved": ["Leaf"],
        "StopOnFailure": ["Failing", "Middle", "tail"],
        "DynamicVirtual": ["Failing", "Leaf"],
    }
    observed = {f"{TYPE}::{name}": [] for name in ENTRIES}
    for line in path.read_text(encoding="ascii").splitlines():
        caller, _, opcode, _, entry, _ = line.split("\t")
        if caller in calls and opcode == ("7D" if calls[caller] in ("Root", "Middle", "Leaf", "Shadow") else "80"):
            observed[entry].append(calls[caller])
        if caller == handlers[0] and opcode == "73":
            observed[entry].append("throw")
    for name in ENTRIES:
        actual = observed[f"{TYPE}::{name}"]
        if actual != selected[name] * 5:
            raise ValueError(f"Unexpected notification or delegate order for {name}: {actual}")


def verify_boundary(work, dll, rows, plain, native):
    # Current first-chance callbacks have not published all their roots.
    # Keep this guard until that outer operation is independently verified.
    expected = rows.read_text(encoding="ascii").splitlines()[0].split("\t")[2:]
    failures = []
    for x, value in zip((0, 1, -1, -2147483648, 2147483647), expected):
        sentinel = 2147483647 if value == "-2147483648" else -2147483648
        failures.append(f"{BOUNDARY}::HiddenCaller input={x} expected={value} actual={sentinel} status=5")
    for host, flags in ((plain, []), (native, ["boundary-trace.tsv"])):
        lines = run(work, host, dll, rows, *flags, expected_code=1)
        observed = [line for line in lines if line.startswith(f"{BOUNDARY}::HiddenCaller ")]
        reason = f" IL_0000: unsupported collection during callback [Notifications.dll!{BOUNDARY}.Collect]"
        if (observed != failures or sum(line.endswith(reason) for line in lines) != 5 or
                f"PASS {BOUNDARY}::Recover 5" not in lines or
                "NovaCLR priority methods=2 rows=10 exceptions=0" not in lines or len(lines) != 12):
            raise ValueError(f"Unexpected nested collection or recovery: {lines}")


def verify(work, plain, native):
    if plain.samefile(native):
        raise ValueError("Supply distinct plain and traced hosts")
    dll, rows, boundary = prepare(work)
    trace = work / "dispatch.tsv"
    expected = [f"PASS {TYPE}::{name} 5" for name in ENTRIES]
    expected.append(f"NovaCLR priority methods={len(ENTRIES)} rows={5 * len(ENTRIES)} exceptions=0")
    if run(work, plain, dll, rows) != expected or run(work, native, dll, rows, trace) != expected:
        raise ValueError("Incomplete native checks")
    verify_trace(trace)
    verify_boundary(work, dll, boundary, plain, native)
    print(f"Both hosts passed {5 * len(ENTRIES)} comparisons, 5 guarded collections and 5 recovery calls")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--output", type=Path, help="new working directory to retain all inputs and the trace")
    args = parser.parse_args()
    if args.output:
        folder = args.output.resolve()
        folder.mkdir(parents=True)
    else:
        folder = Path(tempfile.mkdtemp(prefix="nova-delegate-notifications-")).resolve()
    try:
        verify(folder, args.plain.resolve(strict=True), args.native.resolve(strict=True))
    except BaseException:
        print("Retained evidence in", folder)
        raise
    if not args.output:
        shutil.rmtree(folder)
