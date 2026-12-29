"""Compare suspended array roots with .NET 10 and audit a real external throw."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
METHODS = {"ArrayLocal", "WritableSlice", "ReadonlySlice", "ArrayOperand", "AddressOperand",
           "DelegateOperand", "TwoClosures", "CachedEmpty", "ForeignUnwind",
           "ThreadOperand", "SegmentReleased", "ReadOnlyReleased", "IteratorReleased",
           "SegmentAlive", "CursorAlive", "ReadOnlyAlive", "IteratorAlive", "CachedReadOnly", "MatrixAlive",
           "EmptyReadOnlyReleased", "RecursiveViews", "StructIterator", "TaggedOwners", "MatrixIterator",
           "ReadOnlyOperand", "MatrixOperand", "SignedWide", "UnsignedWideIterator"}


def run(work, *args, expected_status=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    result = subprocess.run(args, cwd=work, capture_output=True, env=env, timeout=240)
    if result.returncode != expected_status:
        raise RuntimeError(f"{args[0]} returned {result.returncode}\n" +
                           (result.stdout + result.stderr).decode("utf-8", errors="replace"))
    if expected_status:
        return result.stderr.decode("utf-8").splitlines()
    return result.stdout.decode("utf-8").splitlines()


def prepare(work):
    sdk, = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise ValueError(f"Requires .NET 10 SDK, got {sdk}")
    print("SDK", sdk, flush=True)
    shutil.copyfile(HERE / "SingleRoots.cs", work / "SingleRoots.cs")
    shutil.copyfile(HERE / "FilterOwner.cs", work / "FilterOwner.cs")
    leaf = work / "leaf"
    leaf.mkdir()
    shutil.copyfile(HERE.parent / "linked_byref/ByrefLeaf.cs", leaf / "ByrefLeaf.cs")
    shutil.copyfile(HERE / "FilterLeaf.cs", leaf / "FilterLeaf.cs")
    (leaf / "ByrefLeaf.csproj").write_text("""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14</LangVersion>
    <DebugType>none</DebugType>
  </PropertyGroup>
</Project>
""", encoding="utf-8")
    (work / "SingleRoots.csproj").write_text("""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14</LangVersion>
    <DebugType>none</DebugType>
    <EnableDefaultCompileItems>false</EnableDefaultCompileItems>
  </PropertyGroup>
  <ItemGroup>
    <Compile Include="SingleRoots.cs;FilterOwner.cs;Program.cs" />
    <ProjectReference Include="leaf/ByrefLeaf.csproj" />
  </ItemGroup>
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
using (var methods = new System.IO.StreamWriter("methods.tsv"))
{
    const BindingFlags all = BindingFlags.Static | BindingFlags.Public |
                             BindingFlags.NonPublic | BindingFlags.DeclaredOnly;
    foreach (Type type in new[] { typeof(FilterOwner), typeof(Borrow.FilterLeaf) })
    foreach (var method in type.GetMethods(all))
    {
        methods.WriteLine($"{type.FullName}::{method.Name}\t{method.MetadataToken:X8}\t" +
                          Convert.ToHexString(method.GetMethodBody().GetILAsByteArray()));
        if (type == typeof(FilterOwner) && method.IsPublic)
        {
            var action = method.CreateDelegate<Func<int, int>>();
            System.IO.File.WriteAllText(method.Name + ".tsv", $"FilterOwner\t{method.Name}\t" +
                string.Join("\t", inputs.Select(action)) + "\n");
        }
    }
}
foreach (var method in typeof(SingleRoots).GetMethods(BindingFlags.Static | BindingFlags.Public))
{
    var action = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"SingleRoots\t{method.Name}\t" + string.Join("\t", inputs.Select(action)));
}
""", encoding="utf-8")
    run(work, "dotnet", "build", "SingleRoots.csproj", "-c", "Release", "--nologo",
        "-m:1", "-p:NuGetAudit=false", "--disable-build-servers")
    folder = work / "bin/Release/net10.0"
    dll, dependency = folder / "SingleRoots.dll", folder / "ByrefLeaf.dll"
    rows = run(work, "dotnet", "--fx-version", "10.0.14", dll)
    names = []
    for row in rows:
        owner, name, *values = row.split("\t")
        if owner != "SingleRoots" or len(values) != 5 or not all(-(2**31) <= int(x) < 2**31 for x in values):
            raise ValueError(f"Unexpected .NET result: {row}")
        names.append(name)
    if set(names) != METHODS or len(names) != len(METHODS):
        raise ValueError("Missing or duplicate method")
    cases = work / "cases.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    for image in (dll, dependency):
        print(image.name, "SHA256", hashlib.sha256(image.read_bytes()).hexdigest(), flush=True)
    return dll, dependency, cases, names


def checked_events(path):
    sys.path.insert(0, str(HERE.parents[2] / "tools/compat/bcl_audit"))
    from linked_events import parse_events

    records = [line.split("\t") for line in path.read_text(encoding="utf-8").splitlines()]
    list(parse_events(records))
    return records


def check_audit(dll, dependency, raw, linked):
    main_hash, leaf_hash = (hashlib.sha256(image.read_bytes()).hexdigest() for image in (dll, dependency))
    events = []
    for line in checked_events(linked):
        caller, source, _, _, _, target, _, callee, event = line
        expected_source = main_hash if event in {"enter", "unwind"} else leaf_hash
        if (caller != "SingleRoots::ForeignUnwind" or callee != "Borrow.Leaf::Raise"
                or source != expected_source or target != leaf_hash):
            raise ValueError(f"Foreign frame identity mismatch: {line}")
        events.append(event)
    if events != ["enter", "throw", "suspend", "resume", "unwind"] * 5:
        raise ValueError(f"Unexpected exception flow: {events}")

    calls = []
    closures = set()
    for line in raw.read_text(encoding="utf-8").splitlines():
        frame, _, opcode, token, entry, _ = line.split("\t")
        if opcode == "28":
            calls.append((entry, frame))
            if frame == "SingleRoots::TwoClosures" and token.startswith("2B"):
                closures.add(token)
    if (len(closures) != 2 or calls.count(("SingleRoots::TwoClosures", "SingleRoots::Collect")) != 20
            or calls.count(("SingleRoots::ForeignUnwind", "SingleRoots::Filter")) != 5
            or calls.count(("SingleRoots::ThreadOperand", "SingleRoots::ThreadFactory")) != 5):
        raise ValueError("Missing suspended frame, second instantiation, filter or factory")
    for method in ("ArrayOperand", "AddressOperand", "ReadOnlyOperand", "MatrixOperand"):
        if calls.count((f"SingleRoots::{method}", "SingleRoots::Collect")) != 10:
            raise ValueError(f"Expected two collections per suspended call in {method}")


def check_route(work, dll, dependency, plain, audit, name):
    route = "FilterOwner::" + name
    expected = [f"PASS {route} 5", "NovaCLR priority methods=1 rows=5 exceptions=0"]
    args = ["--load", dependency, dll, work / (name + ".tsv")]
    if run(work, plain, *args) != expected:
        raise ValueError("Wrong filter callback result")
    print(*expected, sep="\n")
    if not audit:
        return
    raw, linked = work / (name + "-raw.tsv"), work / (name + "-linked.tsv")
    if run(work, audit, *args, raw, linked) != expected:
        raise ValueError("Wrong audited filter callback result")

    source, target = (hashlib.sha256(file.read_bytes()).hexdigest() for file in (dll, dependency))
    methods = {}
    for row in (work / "methods.tsv").read_text(encoding="utf-8-sig").splitlines():
        method, token, body = row.split("\t")
        image = source if method.startswith("FilterOwner::") else target
        methods[method] = (image, token, bytes.fromhex(body))

    # Each entry has one fixed path for all five inputs. Validate the
    # recorded call instructions against the independently extracted IL.
    trace = [line.split("\t") for line in raw.read_text(encoding="utf-8").splitlines()]
    path = trace[:len(trace) // 5]
    if path * 5 != trace:
        raise ValueError(f"Inconsistent dispatch for {route}")
    sites = [i for i, row in enumerate(path) if row[2] == "6F"]
    dispatch, sample = "Borrow.FilterLeaf::Dispatch", "Borrow.FilterLeaf::Sample"
    first = dispatch if name == "Relay" else route
    expected_owners = [first, route, "FilterOwner::Nested", route]
    if name == "Watch":
        # The two outer callvirt sites subscribe and unsubscribe. The
        # runtime notification itself has no IL call and cannot own an edge.
        sites = sites[1:-1]
        expected_owners[1:1] = ["FilterOwner::First"] * 4
        if len({path[i][3] for i in sites}) != 1:
            raise ValueError("Expected one Func<int, int>.Invoke MemberRef")
    if [path[i][0] for i in sites] != expected_owners:
        raise ValueError(f"Missing delegate dispatch for {route}")
    if len({tuple(path[i]) for i in sites}) != len(sites):
        raise ValueError("Duplicate Invoke site")

    def call(index, callee):
        owner, il, opcode, operand, entry, caller = path[index]
        src, token, body = methods[owner]
        dst, dest, _ = methods[callee]
        offset = int(il[3:], 16)
        original = bytes.fromhex(opcode) + int(operand, 16).to_bytes(4, "little")
        if (entry != route or token != caller or opcode not in ("28", "6F") or
                body[offset:offset + 5] != original):
            raise ValueError(f"Wrong callback instruction {path[index]}")
        return [route, src, token, il, operand, dst, dest, callee]

    def fault(owner, opcode):
        image, token, body = methods[owner]
        if body.count(opcode) != 1:
            raise ValueError(f"Ambiguous exception site in {owner}")
        il = f"IL_{body.index(opcode):04X}"
        return [route, image, token, il, "00000000", image, token, owner]

    def sample_pair(index):
        edge = call(index, sample)
        return [[*edge, "enter"], [*edge, "return"]]

    # The filter runs before unwind. In Relay the external callee invokes a
    # local callback whose helper throws first. The callback then rethrows.
    if name in ("Route", "Watch"):
        divide = "Borrow.FilterLeaf::Divide"
        chain = [call(sites[0], divide)]
        thrown = fault(divide, b"\x5b\x2a")
        events = [[*chain[0], "enter"], [*thrown, "throw"]]
    else:
        callback, inner = "FilterOwner::Reenter", "FilterOwner::Inner"
        chain = [call(sites[0] - 1, dispatch), call(sites[0], callback)]
        helper, = [call(i, inner) for i, row in enumerate(path)
                   if row[0] == callback and row[3] == methods[inner][1]]
        thrown = fault(callback, b"\xfe\x1a")
        events = [[*chain[0], "enter"], [*chain[1], "enter"], [*helper, "enter"],
                  [*fault(inner, b"\x5b\x2a"), "throw"], [*helper, "unwind"], [*thrown, "rethrow"]]
    if name == "Watch":
        # A first-chance observer raises and handles its own exception.
        # Its filter and the outer filter both call imported delegates.
        nested = call(sites[1], divide)
        events.extend(([*thrown, "suspend"], [*nested, "enter"],
                       [*thrown, "throw"], [*thrown, "suspend"]))
        events.extend(sample_pair(sites[2]))
        events.extend(sample_pair(sites[3]))
        events.extend(([*thrown, "resume"], [*nested, "unwind"]))
        events.extend(sample_pair(sites[4]))
        events.append([*thrown, "resume"])
    events.append([*thrown, "suspend"])
    events.extend(sample_pair(sites[-3]))
    events.extend(sample_pair(sites[-2]))
    events.append([*thrown, "resume"])
    events.extend([*edge, "unwind"] for edge in reversed(chain))
    events.extend(sample_pair(sites[-1]))
    actual = checked_events(linked)
    if actual != events * 5:
        raise ValueError("Wrong filter callback identity, call site or unwind order")
    print(f"PASS {name} callback identities, filter and unwind ({len(actual)} events)")


def verify(work, plain, audit, native_test):
    dll, dependency, cases, names = prepare(work)
    expected = [f"PASS SingleRoots::{name} 5" for name in names]
    expected.append(f"NovaCLR priority methods={len(names)} rows={len(names) * 5} exceptions=0")
    raw, linked = work / "raw.tsv", work / "linked.tsv"
    foreign = work / "foreign.tsv"
    rows = dict(zip(names, cases.read_text(encoding="ascii").splitlines(), strict=True))
    foreign.write_text(rows["ForeignUnwind"] + "\n", encoding="ascii")
    # A neighboring image alone cannot supply the registered foreign method.
    errors = run(work, plain, dll, foreign, expected_status=1)
    rejects = [line for line in errors if line.startswith("SingleRoots::ForeignUnwind input=")]
    if len(rejects) != 5 or any(not line.endswith(" status=5") for line in rejects):
        raise ValueError(f"Missing dependency did not fail closed: {errors}")
    # Each case starts a fresh heap. A prior allocation could otherwise hide
    # a numeric collision between a wide vector id and a managed weak target.
    for name in ("SignedWide", "UnsignedWideIterator"):
        selected = work / f"{name}.tsv"
        selected.write_text(rows[name] + "\n", encoding="ascii")
        if run(work, plain, "--load", dependency, dll, selected) != [
                f"PASS SingleRoots::{name} 5", "NovaCLR priority methods=1 rows=5 exceptions=0"]:
            raise ValueError(f"Wide id retained a dead managed array in {name}")
    hosts = [(plain, [])]
    if audit:
        hosts.append((audit, [raw, linked]))
    for host, extra in hosts:
        actual = run(work, host, "--load", dependency, dll, cases, *extra)
        if actual != expected:
            raise ValueError(f"Unexpected host output from {host}: {actual}")
    print(*expected, sep="\n")
    print("PASS missing dependency refusal and loaded exception result")
    print("PASS independent signed matrix and unsigned cursor root exclusions")
    if audit:
        check_audit(dll, dependency, raw, linked)
        print("PASS audit image identity, suspended operands and exception flow")
    if native_test:
        print(*run(work, native_test.resolve(strict=True), dll), sep="\n")
    for name in ("Route", "Relay", "Watch"):
        check_route(work, dll, dependency, plain, audit, name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--audit", type=Path, help="run both hosts and check the audit traces")
    mode.add_argument("--plain-only", action="store_true", help="skip the separate audit build")
    parser.add_argument("--native-test", type=Path)
    parser.add_argument("--output", type=Path)
    options = parser.parse_args()
    if options.output:
        directory = options.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-single-roots-")).resolve()
    try:
        audit_host = options.audit.resolve(strict=True) if options.audit else None
        verify(directory, options.plain.resolve(strict=True), audit_host, options.native_test)
    except Exception:
        print("Retained evidence in", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
