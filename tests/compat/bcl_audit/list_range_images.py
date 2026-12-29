"""Public AddRange / InsertRange using verified, assembly-scoped callback slots."""
import argparse
from pathlib import Path
import re
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import args, parse_events
from list_range_linked import APPEND, INSERT, LIST, SLOTS, TARGETS, native
from list_add import COLLECTIONS
from migration import require

LIBRARY = r"""
using System;
using System.Collections;
using System.Collections.Generic;

namespace Shared;
public sealed class Items : IEnumerable<int>, IEnumerator<int> {
    readonly int seed;
    readonly int mode;
    int position;
    int history;
    public Items(int x, int m) { seed = x; mode = m; }
    public int History() => history;
    public IEnumerator<int> GetEnumerator() {
        history = history * 5 + 1;
        if (mode == 3) throw new ArgumentException();
        if (mode == 2) return new Items(seed + 1, 8);
        return this;
    }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool MoveNext() {
        history = history * 5 + 2;
        if (mode == 8) GC.Collect();
        ++position;
        if (position == 2 && (mode == 4 || mode == 7)) throw new ArgumentException();
        return mode != 1 && position <= 3;
    }
    public int Current {
        get {
            history = history * 5 + 3;
            if (mode == 5 && position == 2) throw new ArgumentException();
            if (mode == 8) GC.Collect();
            return seed + position * DELTA;
        }
    }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose() {
        IMPLICIT
    }
    EXPLICIT
}
"""
DISPOSE = """history = history * 5 + 4;
        if (mode == 8) GC.Collect();
        if (mode == 6 || mode == 7) throw new InvalidOperationException();"""
CALLER = r"""
extern alias L;
extern alias R;
using System;
using System.Collections.Generic;
using Left = L::Shared.Items;
using Right = R::Shared.Items;

public static class Entry {
    CASES
    public static int Both(int x) {
        var a = new List<int>(1) { 9 };
        var l = new Left(x, 0);
        var r = new Right(~x, 0);
        a.AddRange(l);
        GC.Collect();
        a.InsertRange(1, r);
        int sum = 0;
        for (int i = 0; i < a.Count; ++i) sum = sum * 397 + a[i];
        return sum + l.History() * 3 + r.History();
    }
    public static int BadIndex(int x) {
        var a = new List<int>();
        var r = new Right(x, 3);
        try { a.InsertRange(1, r); return -1; }
        catch (ArgumentOutOfRangeException) { return r.History(); }
    }
    public static int Filtered(int x) {
        var a = new List<int>();
        var r = new Right(x, 4);
        int first = 0;
        try { a.AddRange(r); return -1; }
        catch (ArgumentException) when ((first = r.History()) != 0) { return a[0] + first + r.History(); }
    }
    public static int UnhandledRead(int x) {
        var a = new List<int>();
        a.AddRange(new Left(x, 5));
        return -1;
    }
    public static int UnhandledClose(int x) {
        var a = new List<int>();
        a.InsertRange(0, new Right(x, 7));
        return -1;
    }
    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] { METHODS }) {
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, x => {
                try { return run(x); }
                catch (ArgumentException) when (run == UnhandledRead) { return 0; }
                catch (InvalidOperationException) when (run == UnhandledClose) { return 0; }
                catch (ArgumentException) when (run == UnhandledClose) { throw new Exception("not replaced"); }
            })));
        }
    }
}
"""
MODES = ("Collect", "Empty", "New", "Open", "Move", "Read", "Dispose", "Replace", "Reclaim")
REGULAR = tuple(prefix + name for prefix in ("Left", "Right") for name in MODES)
FAULTS = ("UnhandledRead", "UnhandledClose")
NAMES = REGULAR + ("Both", "BadIndex", "Filtered") + FAULTS


def program():
    cases = []
    for name in REGULAR:
        append = name.startswith("Left")
        owner = "Left" if append else "Right"
        method = "AddRange(" if append else "InsertRange(1, "
        cases.append(f"""public static int {name}(int x) {{
        var a = new List<int>(2) {{ 7, 11 }};
        var source = new {owner}(x, {MODES.index(name[len(owner):])});
        int result = 0;
        try {{ a.{method}source); }}
        catch (ArgumentException) {{ result = 37; }}
        catch (InvalidOperationException) {{ result = 53; }}
        GC.Collect();
        for (int i = 0; i < a.Count; ++i) result = result * 31 + a[i];
        return result + source.History() + a.Capacity;
    }}""")
    return CALLER.replace("CASES", "\n    ".join(cases)).replace("METHODS", ", ".join(NAMES))


def inputs():
    left = LIBRARY.replace("DELTA", "17").replace("IMPLICIT", DISPOSE).replace("EXPLICIT", "")
    explicit = "void IDisposable.Dispose() {\n        " + DISPOSE + "\n    }"
    right = LIBRARY.replace("DELTA", "101").replace("IMPLICIT", "history = -31;").replace("EXPLICIT", explicit)
    return {"LeftItems": left, "RightItems": right, "ForeignRange": program()}


def project(name):
    props = """<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup>
    <TargetFramework>net10.0</TargetFramework><LangVersion>14</LangVersion>
    <NuGetAudit>false</NuGetAudit><Deterministic>true</Deterministic>
"""
    if name == "ForeignRange":
        props += """    <OutputType>Exe</OutputType>
  </PropertyGroup><ItemGroup>
    <ProjectReference Include="../LeftItems/LeftItems.csproj" Aliases="L" />
    <ProjectReference Include="../RightItems/RightItems.csproj" Aliases="R" />
  </ItemGroup>"""
    else:
        props += "</PropertyGroup>"
    return props + "</Project>\n"


def reference(out, proof=None):
    caller = out / "ForeignRange"
    output = caller / "bin/Release/net10.0"
    dll = output / "ForeignRange.dll"
    lib = [output / "LeftItems.dll", output / "RightItems.dll"]
    for name, code in inputs().items():
        for ext, expected in ((".cs", code), (".csproj", project(name))):
            path = out / name / (name + ext)
            if dll.exists():
                require(path.read_text(encoding="utf-8") == expected, "changed cached caller")
            else:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(expected, encoding="utf-8")
    if not dll.exists():
        version = subprocess.check_output(["dotnet", "--version"], cwd=caller, text=True).strip()
        require(version == "10.0.403", "unexpected .NET SDK")
        subprocess.run(["dotnet", "build", "-c", "Release", "-m:1", "--nologo"],
                       cwd=caller, timeout=300, check=True)
    result = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                            timeout=120, capture_output=True, check=True)
    require(digest(Path(result.stderr.decode().strip())) == CORE, "unexpected reference CoreLib")
    oracle = {}
    for line in result.stdout.decode().splitlines():
        entry, name, *values = line.split("\t")
        require(entry == "Entry" and name not in oracle and len(values) == len(INPUTS), line)
        oracle[name] = list(map(int, values))
    require(tuple(oracle) == NAMES and digest(lib[0]) != digest(lib[1]), "invalid cross-image oracle")
    ((proof or out) / "oracle.tsv").write_bytes(result.stdout)
    return dll, lib, oracle


INSPECT = r"""
using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.Loader;
public static class Inspect {
    public static void Main(string[] args) {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        for (int i = 0; i < args.Length; ++i) {
            var scope = new AssemblyLoadContext("metadata", true);
            var module = scope.LoadFromAssemblyPath(args[i]);
            var type = module.GetType("Shared.Items", true);
            foreach (var contract in new[] {typeof(IEnumerable<int>), typeof(IEnumerator<int>),
                                          typeof(IEnumerator), typeof(IDisposable)}) {
                var map = type.GetInterfaceMap(contract);
                for (int k = 0; k < map.TargetMethods.Length; ++k) {
                    var declaration = map.InterfaceMethods[k];
                    if (contract == typeof(IEnumerator) && declaration.Name != "MoveNext") continue;
                    var implementation = map.TargetMethods[k];
                    string owner = (contract.IsGenericType ? contract.GetGenericTypeDefinition() : contract).FullName;
                    Console.WriteLine($"{i}\t{module.ManifestModule.ModuleVersionId}\t{module.FullName}\t" +
                        $"{owner}::{declaration.Name}\t{declaration.MetadataToken:X8}\t" +
                        $"{implementation.MetadataToken:X8}\t{type.FullName}::{implementation.Name}");
                }
            }
            scope.Unload();
        }
    }
}
"""


def symbols(out, caller, libraries, proof=None):
    # The inspector reads the physical MethodImpl map independently of the
    # implementation under test. It is never loaded by either NovaCLR host.
    inspector = out / "Inspector/bin/Release/net10.0/Inspector.dll"
    variable = out / "Alternative/bin/Release/net10.0/LeftItems.dll"
    alternate = inputs()["LeftItems"].replace("position * 17", "position * 907")
    specification = project("Inspector").replace("</PropertyGroup>", """<OutputType>Exe</OutputType>
    </PropertyGroup><ItemGroup>
      <ProjectReference Include="../Alternative/LeftItems.csproj" ReferenceOutputAssembly="false" />
    </ItemGroup>""")
    for directory, name, code, properties in (("Alternative", "LeftItems", alternate, project("LeftItems")),
                                               ("Inspector", "Inspector", INSPECT, specification)):
        folder = out / directory
        folder.mkdir(exist_ok=True)
        for file, contents in ((folder / (name + ".csproj"), properties), (folder / (name + ".cs"), code)):
            if inspector.exists():
                require(file.read_text(encoding="utf-8") == contents, "changed inspector")
            else:
                file.write_text(contents, encoding="utf-8")
    if not inspector.exists():
        subprocess.run(["dotnet", "build", "-c", "Release", "-m:1", "--nologo"],
                       cwd=out / "Inspector", timeout=300, check=True)
    libs = [*libraries, variable]
    result = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", inspector, *libs],
                            timeout=90, capture_output=True, check=True)
    require(digest(Path(result.stderr.decode().strip())) == CORE, "metadata CoreLib mismatch")
    ((proof or out) / "slots.tsv").write_bytes(result.stdout)
    bindings = {}
    identities = {}
    for line in result.stdout.decode().splitlines():
        index, mvid, assembly, face, slot, method, name = line.split("\t")
        image = libs[int(index)]
        require(identities.setdefault(image, (mvid, assembly)) == (mvid, assembly), "unstable image identity")
        key = (digest(image), slot, face)
        require(key not in bindings, "duplicate callback slot")
        bindings[key] = (method, name)
    require(len(bindings) == 12 and len({identity[0] for identity in identities.values()}) == 3 and
            identities[variable][1] == identities[libs[0]][1] != identities[libs[1]][1], "bad metadata scopes")
    return variable, bindings


def alternate(out, caller, libraries, replacement):
    from shutil import copyfile

    directory = out / "replacement"
    directory.mkdir(exist_ok=True)
    for suffix in (".dll", ".deps.json", ".runtimeconfig.json"):
        original = caller.with_suffix(suffix)
        copyfile(original, directory / original.name)
    copyfile(replacement, directory / libraries[0].name)
    copyfile(libraries[1], directory / libraries[1].name)
    process = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", directory / caller.name],
                             capture_output=True, check=True, timeout=90)
    require(digest(Path(process.stderr.decode().strip())) == CORE, "changed replacement CoreLib")
    (out / "replacement.oracle.tsv").write_bytes(process.stdout)
    oracle = {}
    for row in process.stdout.decode().splitlines():
        entry, name, *values = row.split("\t")
        require(entry == "Entry" and name not in oracle and len(values) == len(INPUTS), row)
        oracle[name] = list(map(int, values))
    require(tuple(oracle) == NAMES, "incomplete replacement caller")
    return oracle


def routes(name, images):
    left, right = images
    if name == "Both":
        return [(APPEND, left), (INSERT, right)]
    if name == "Filtered":
        return [(APPEND, right)]
    if name.startswith("Left") or name == "UnhandledRead":
        return [(APPEND, left)]
    return [(INSERT, right)]


def allowed(caller, images, mapping):
    # All caller bodies are emitted in declaration order. Each projected
    # interface map comes from Inspector, independently of any runtime trace.
    ledger = set()
    for index, name in enumerate(NAMES, 1):
        for public, target in routes(name, images):
            for (image, token, face), (physical, method) in mapping.items():
                if image == target:
                    ledger.add(((caller, f"{0x06000000 + index:08X}"), (CORE, TARGETS[public]),
                                (CORE, token, face), (image, physical, method)))
    return ledger


def capture(hosts, fx, caller, out, label, selection, oracle, status):
    cases = out / (label + ".tsv")
    cases.write_text("".join(f"Entry\t{name}\t" + "\t".join(map(str, oracle[name])) + "\n"
                             for name in selection), encoding="ascii")
    traces = [out / (label + suffix) for suffix in (".dispatch.tsv", ".managed.tsv")]
    responses = []
    for host in ("priority_plain", "bcl_audit_host"):
        logs = traces if host == "bcl_audit_host" else []
        run = subprocess.run([hosts / (host + ".exe"), *args(fx), caller, cases, *logs],
                             capture_output=True, timeout=300)
        data = run.stdout + run.stderr
        (out / (label + "." + host + ".log")).write_bytes(data)
        responses.append((run.returncode, data))
    require(responses[0] == responses[1], label + " ordinary and audit hosts disagree")
    rc, raw = responses[0]
    report = raw.decode("utf-8")
    count = len(selection) * len(INPUTS)
    require(rc == int(status != 0) and f"methods={len(selection)} rows={count} " in report and
            "sentinel overwritten" not in report, label + " incomplete or damaged results")
    if status:
        failed = re.findall(r"Entry::(\w+) input=(-?\d+) expected=(-?\d+) actual=(-?\d+) status=(\d+)", report)
        require(failed == [(name, str(x), str(want), "-2147483648", str(status)) for name in selection
                           for x, want in zip(INPUTS, oracle[name], strict=True)], label + " wrong failures")
    else:
        require(re.findall(r"PASS Entry::(\w+) 5", report) == list(selection), label + " bad normal returns")
    dispatch, managed = [[line.split("\t") for line in path.read_text(encoding="utf-8").splitlines()]
                         for path in traces]
    if status not in (0, 6):
        require(not dispatch and not managed, label + " rejection after execution")
    print(f"{label} rows={count} status={status} managed={len(managed)}", flush=True)
    return dispatch, managed, report


def callbacks(frame, name, image, public, slots):
    if name == "BadIndex":
        require(frame.outcome == "unwind" and not any(e.event == "callback" for e in frame.events()),
                "opened invalid source")
        return 0
    mode = next((s for s in MODES if name in ("Left" + s, "Right" + s)), "")
    mode = {"Filtered": "Move", "UnhandledClose": "Replace", "UnhandledRead": "Read"}.get(name, mode)
    path = {"Open": "o", "Empty": "OMD", "Move": "OMCPmD", "Read": "OMCPMcD",
            "Replace": "OMCPmd", "Dispose": "OMCPMCPMCPMd"}.get(mode, "OMCPMCPMCPMD")
    require(frame.outcome == ("return" if path == path.upper() else "unwind"), name + " wrong exit")
    direct = [event for event in frame.events() if event.row[1:3] == (CORE, frame.row[6])]
    position = 0
    append = public == APPEND
    count = 0
    for operation in path:
        if operation == "P":
            actual = [e.row[3:] for e in direct[position:position + 2]]
            expected = ("IL_007E", "0A0012BD", CORE, "0600A450", LIST + "Add") if append else (
                "IL_00EE", "0A002061", CORE, "0600A478", LIST + "Insert")
            require(actual == [expected, expected] and [e.event for e in direct[position:position + 2]] ==
                    ["enter", "return"], name + " wrong managed mutation")
            position += 2
            continue
        a, i, operand, token, _, _ = SLOTS[operation.upper()]
        service, begin, end = direct[position:position + 3]
        require(service.event == "service" and service.row[3:7] ==
                (f"IL_{a if append else i:04X}", operand, CORE, token), name + " wrong slot")
        target = slots[image, token, service.row[7]]
        require(begin.event == "callback" and begin.row == end.row and
                begin.row[5:] == (image, *target) and begin.row[:5] == service.row[:5] and
                end.event == ("callback-unwind" if operation.islower() else "callback-return"),
                name + " wrong callback identity")
        position += 3
        count += 1
    require(position == len(direct), name + " unexpected call")
    return count


def audit(data, selection, caller, images, slots):
    trace, managed, report = data
    require(not native(trace), "native range event")
    frames = list(parse_events(managed, imported_cursors=allowed(caller, images, slots)))
    public = [frame for frame in frames if frame.row[7] in TARGETS]
    expected = [(name, method, image) for name in selection for _ in INPUTS
                for method, image in routes(name, images)]
    count = 0
    for frame, (name, method, image) in zip(public, expected, strict=True):
        require(frame.row[0] == "Entry::" + name and frame.row[1] == caller and
                frame.row[2] == f"{0x06000001 + NAMES.index(name):08X}" and
                frame.row[4].startswith("0A") and frame.row[5:] == (CORE, TARGETS[method], method),
                name + " bad root identity")
        count += callbacks(frame, name, image, method, slots)
    if "LeftNew" in selection or "RightNew" in selection:
        for name, image in zip(("LeftNew", "RightNew"), images, strict=True):
            if name not in selection:
                continue
            constructors = [f for f in frames if f.row[0] == "Entry::" + name and
                            f.row[1] == image and f.row[7] == "Shared.Items::.ctor"]
            require(len(constructors) == len(INPUTS) and
                    all(f.row[2:7] == ("06000003", "IL_0031", "06000001", image, "06000001") and
                        f.outcome == "return" for f in constructors), "bad foreign constructor")
    if "Filtered" in selection:
        marks = [row for row in managed if row[0] == "Entry::Filtered" and
                 ((row[7] == "Shared.Items::History" and row[8] == "enter") or
                  row[8] == "callback-unwind" or (row[8] == "callback" and row[4] == "060015A4"))]
        require([row[3] for row in marks] == ["IL_0029", "IL_0084", "IL_0091", "IL_0043"] * len(INPUTS),
                "foreign filter / cleanup order")
    if tuple(selection) == FAULTS:
        for origin in ("0x06000006 IL_0027: System.ArgumentException [LeftItems.dll!Shared.Items.get_Current]",
                       "0x0600000A IL_0035: System.InvalidOperationException "
                       "[RightItems.dll!Shared.Items.System.IDisposable.Dispose]"):
            require(report.count(origin) == len(INPUTS), "incorrect foreign exception origin")
    print(f"verified range entries={len(public)} callbacks={count} native=0", flush=True)


def forged(data, caller, images, slots):
    rows = [row for row in data if row[0] == "Entry::RightCollect"]
    trusted = allowed(caller, images, slots)

    def reject(events, ledger):
        try:
            list(parse_events(events, imported_cursors=ledger))
        except ValueError:
            return
        raise ValueError("unattributed cross-image callback admitted")

    reject(rows, ())
    for method, changes in (("MoveNext", {5: images[0]}),
                            ("MoveNext", {4: "060015A4"}),
                            ("MoveNext", {5: caller}),
                            ("System.IDisposable.Dispose", {6: "06000009", 7: "Shared.Items::Dispose"}),
                            ("System.IDisposable.Dispose", {3: "IL_0001"})):
        modified = [list(r) for r in rows]
        pos = next(k for k, row in enumerate(rows) if row[8] == "callback" and
                   row[7] == "Shared.Items::" + method)
        for target in (modified[pos], modified[pos + 1]):
            for key, value in changes.items():
                target[key] = value
        reject(modified, trusted)
    for entry, method in (("RightNew", "Shared.Items::.ctor"), ("Filtered", "Shared.Items::History")):
        mutated = [list(row) for row in data if row[0] == "Entry::" + entry]
        start = next(i for i, r in enumerate(mutated) if r[8] == "callback")
        nested = next(i for i, r in enumerate(mutated) if i > start and r[7] == method and r[8] == "enter")
        require(mutated[nested + 1][8] == "return", "expected adjacent nested call")
        for row in mutated[nested:nested + 2]:
            row[2] = "06001234"
        reject(mutated, trusted)
    print("PASS eight scope, target, slot, caller, explicit Dispose and nested-source negatives")


def generations(client, caller, libraries, replacement, fx, out, first, second):
    result = subprocess.run([client, caller, libraries[0], replacement, libraries[1], *fx],
                            capture_output=True, timeout=480)
    (out / "generations.tsv").write_bytes(result.stdout)
    (out / "generations.err").write_bytes(result.stderr)
    result.check_returncode()
    rows = result.stdout.decode().splitlines()
    want = []
    for n, oracle in enumerate((first, second, first)):
        for method in (("RightCollect" if n == 1 else "LeftCollect"), "Both", "LeftNew", "RightReclaim",
                       "Filtered", "Both", "RightCollect"):
            want.append(f"{n}\t{method}\t" + "\t".join(map(str, oracle[method])))
    require(rows == want and first["Both"] != second["Both"], "stale foreign implementation")
    errors = result.stderr.decode()
    require(errors.count("status=5") == 9 and errors.count("status=6") == 6 and
            errors.count("LeftItems.dll!Shared.Items.get_Current") == 3 and
            errors.count("RightItems.dll!Shared.Items.System.IDisposable.Dispose") == 3, "wrong context outcomes")
    print("PASS three context generations, missing then loaded, same-identity replacement and retirement")


def client(build, out):
    if not build:
        return None
    exe = out / "generations.exe"
    here = Path(__file__).resolve().parent
    c = here / "list_range_images.c"
    contract = here.parents[2] / "docs/contracts"
    subprocess.run(["cl", "/nologo", "/std:c11", "/MD", "/utf-8", "/O2", "/W4", "/WX",
                    "/I" + str(contract), "/Fo" + str(out / "generations.obj"),
                    "/Fe" + str(exe), c, build / "novaclr.lib"], cwd=out, check=True, timeout=300)
    return exe


def verify(hosts, runtime, out, build=None, check=None, baseline=None, cache=None):
    out.mkdir(parents=True)
    framework = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in framework]
    require(all(digest(path) == framework[path.name] for path in fx), "framework drift")
    work = cache or out
    caller, libraries, oracle = reference(work, out)
    replacement, mapping = symbols(work, caller, libraries, out)
    alternate_oracle = alternate(out, caller, libraries, replacement)
    roots = [digest(path) for path in libraries]
    caller_hash = digest(caller)
    normal = NAMES[:-len(FAULTS)]
    if baseline:
        capture(baseline, fx + libraries, caller, out, "before", NAMES, oracle, 3)
    for label, order in (("forward", fx + libraries), ("reverse", (fx + libraries)[::-1])):
        for group, selected, status in ((label, normal, 0), (label + "-faults", FAULTS, 6)):
            data = capture(hosts, order, caller, out, group, selected, oracle, status)
            audit(data, selected, caller_hash, roots, mapping)
            if group == "forward":
                forged(data[1], caller_hash, roots, mapping)
    changed = [replacement, libraries[1]]
    changed_data = capture(hosts, fx + changed, caller, out, "replacement", normal, alternate_oracle, 0)
    audit(changed_data, normal, caller_hash, [digest(path) for path in changed], mapping)
    for name, selected, present in (("left", ("LeftCollect", "Both"), [libraries[1]]),
                                    ("right", ("RightCollect", "Both"), [libraries[0]]),
                                    ("ambiguous", ("LeftCollect", "Both"), [*libraries, replacement])):
        capture(hosts, fx + present, caller, out, "missing-" + name, selected, oracle, 5)
    for missing in ("System.Runtime.dll", "System.Collections.dll", "System.Private.CoreLib.dll"):
        present = [image for image in fx if image.name != missing]
        # The linked list reader already requires CoreLib at plan time.
        expected = 5 if missing == "System.Private.CoreLib.dll" else 3
        if baseline:
            capture(baseline, present + libraries, caller, out, "before-without-" + missing,
                    ("LeftCollect", "RightCollect"), oracle, expected)
        capture(hosts, present + libraries, caller, out, "without-" + missing,
                ("LeftCollect", "RightCollect"), oracle, expected)
    # An explicit implementation cannot silently fall back to the public
    # method when its MethodImpl body no longer matches the declared slot.
    source = libraries[1].read_bytes()
    method = b"System.IDisposable.Dispose\x00"
    require(source.count(method) == 1, "ambiguous explicit disposer")
    folder = out / "bad-slot"
    folder.mkdir()
    invalid = folder / libraries[1].name
    invalid.write_bytes(source.replace(method, method.replace(b"Dispose", b"DisposX")))
    capture(hosts, fx + [libraries[0], invalid], caller, out, "bad-slot",
            ("RightCollect", "RightDispose"), oracle, 3)
    consumer = check or client(build, out)
    if consumer:
        generations(consumer, caller, libraries, replacement, fx, out, oracle, alternate_oracle)
    print("PASS both hosts with two libraries, reversed loads and another MVID")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out", "baseline", "cache"):
        parser.add_argument("--" + key, type=Path, required=key in ("hosts", "runtime", "out"))
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--check", type=Path)
    group.add_argument("--build", type=Path)
    verify(**{k: v.resolve() if v else None for k, v in vars(parser.parse_args()).items()})
