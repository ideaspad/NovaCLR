"""TASK-049 separate protected assignments and source-specific evidence indexes."""

import argparse
from collections import Counter, defaultdict
import csv
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from assign import (KEY, KINDS, PACK_VERSION, ROOT, SDK, TOTAL, check_input, digest, owner,
                    require, review, SPECIAL_CHECKS, task, write_csv)
from protected import invoke
import delegate_refs
import priority
import replay
import srm
import span_refs
import numeric_refs
import isa_refs
import isa_pointer_refs

HERE = Path(__file__).resolve().parent
TESTS = ROOT / "tests/compat"


def call_sites(work, priority_folder=priority.ARCHIVE):
    work.mkdir()
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    (work / "global.json").write_text(
        json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}), encoding="utf-8")
    paths = []
    for suite, source, project in (
        ("atomic", "Program.cs", "Reference"),
        ("text", "Reference.cs", "Reference"),
        ("guid", "Program.cs", "Reference"),
        ("typed_strings", "fixture/Strings.cs", "StringCases"),
        ("dynamic_strings", "fixture/Dynamic.cs", "DynamicStrings"),
        ("span_slice", "SliceProbe.cs", "SliceProbe"),
        ("array_ops", "ArrayProbe.cs", "ArrayProbe"),
        ("virtual_delegates", "Fixture.cs", "Fixture"),
        ("typed_delegates", "Program.cs", "Oracle"),
        ("gc_lifetime", "Reference.cs", "Reference"),
        ("monitor", "Program.cs", "Reference"),
        ("numeric", "Program.cs", "Reference"),
        ("calendar_exec", "CalendarExec.cs", "CalendarExec"),
        ("linq_exec", "LinqExec.cs", "LinqExec"),
    ):
        folder = work / ("src-" + suite)
        folder.mkdir()
        original = TESTS / suite / source
        shutil.copyfile(original, folder / original.name)
        if suite == "gc_lifetime":
            shutil.copyfile(original.with_name("Generations.cs"), folder / "Generations.cs")
        shutil.copyfile(original.with_name(project + ".csproj"), folder / (project + ".csproj"))
        paths.append(work / suite / (project + ".dll"))
    folder = work / "src-priority"
    folder.mkdir()
    for original in [priority.FIXTURE / "Priority.csproj", *priority.FIXTURE.glob("*.cs")]:
        shutil.copyfile(original, folder / original.name)
    priority_dll = work / "priority/Priority.dll"
    paths.append(priority_dll)
    folder = work / "src-family"
    folder.mkdir()
    for source in (HERE / "Calls.cs", HERE.parent / "surface/Signatures.cs",
                   HERE.parent / "surface/Surface.csproj", TESTS / "coverage/FamilyCases.cs"):
        shutil.copyfile(source, folder / source.name)
    compile_all(work)
    require(digest(work / "typed_strings/StringCases.dll") ==
            "0d102cabfff92d5e3c47f64aee2219a2f8010e32d2524a35d26cfd8e191992de",
            "typed_strings fixture changed")
    result = invoke(work, "exec", "--fx-version", PACK_VERSION, work / "family/Surface.dll", *paths)
    records = replay.archived()
    summary, sites = priority.archived(priority_folder)
    require(digest(priority_dll) == summary["dll_sha256"], "priority fixture differs from replay")
    for path in paths:
        suite = path.parent.name
        if suite in records:
            expected = records[suite]
            if expected["reference"] == "vectors":
                vectors = work / (suite + ".txt")
                invoke(work, "exec", "--fx-version", expected["runtime"], path, vectors)
                path = vectors
            require(digest(path) == expected["reference_sha256"], f"replay digest mismatch: {suite}")
    decoded = [json.loads(line) for line in result.splitlines()]
    traced, _ = priority.join([r for r in decoded if r["suite"] == "priority"], sites, summary["entries"])
    reader = work / "family/Surface.dll"
    folder = probe_archives(priority_folder)
    explicit = (srm.rebuild(work, reader, folder / srm.ARCHIVE.name)
                + span_refs.rebuild(work, reader, folder / span_refs.ARCHIVE.name)
                + numeric_refs.rebuild(work, reader, folder / numeric_refs.ARCHIVE.name)
                + delegate_refs.rebuild(work, reader, folder / delegate_refs.ARCHIVE.name)
                + isa_refs.rebuild(work, reader, folder / isa_refs.ARCHIVE.name)
                + isa_pointer_refs.rebuild(work, reader, folder / isa_pointer_refs.ARCHIVE.name))
    return [r for r in decoded if r["suite"] != "priority"] + traced + explicit


def compile_all(work):
    # Each project keeps its own intermediate directory. Avoid starting
    # independent SDK processes on a shared build machine.
    (work / "Compile.proj").write_text("""<Project>
  <ItemGroup><Fixture Include="src-*/*.csproj" /></ItemGroup>
  <Target Name="Compile">
    <MSBuild Projects="@(Fixture)" Targets="Restore" />
    <MSBuild Projects="@(Fixture)" Targets="Build" />
  </Target>
</Project>""", encoding="utf-8")
    invoke(work, "msbuild", "Compile.proj", "-t:Compile", "-m:1", "-v:q", "-p:Configuration=Release",
           "-p:Platform=AnyCPU", "-p:NuGetAudit=false", f"-p:RestoreConfigFile={work/'NuGet.Config'}")
    for source in work.glob("src-*"):
        suite = source.name.removeprefix("src-")
        shutil.copytree(source / "bin/Release/net10.0", work / suite)


# Scope is fixed by the test subject. A reference execution or a helper test
# can never fill a managed-call slot, even when their signatures are identical.
SUITES = {
    isa_refs.SUITE: ("MANAGED_CASE", 34, isa_refs.LABEL),
    isa_pointer_refs.SUITE: ("MANAGED_CASE", 34, isa_pointer_refs.LABEL),
    **{suite: ("MANAGED_CASE", 33, "compat_priority_" + suite) for suite in delegate_refs.SUITES},
    span_refs.SUITE: ("MANAGED_CASE", 31, span_refs.LABEL),
    numeric_refs.SUITE: ("MANAGED_CASE", 34, numeric_refs.LABEL),
    **{suite: ("MANAGED_CASE", owner, "compat_priority_" + suite)
       for suite, (_, _, _, owner) in srm.SUITES.items()},
    "priority": ("MANAGED_CASE", 49, priority.SOURCE),
    "intrinsics": ("MANAGED_CASE", 16, "compat_intrinsics"),
    "typed_strings": ("MANAGED_CASE", 32, "compat_typed_strings"),
    "text": ("COMPONENT_CASE", 19, "compat_text"),
    "atomic": ("COMPONENT_CASE", 21, "compat_atomic"),
    "guid": ("COMPONENT_CASE", 23, "guid/README.txt"),
    "family": ("REFERENCE_ONLY", 49, "coverage/FamilyCases.cs"),
    "dynamic_strings": ("MANAGED_CASE", 32, "compat_dynamic_strings"),
    "span_slice": ("MANAGED_CASE", 31, "compat_span_slice"),
    "array_ops": ("MANAGED_CASE", 31, "compat_array_ops"),
    "virtual_delegates": ("MANAGED_CASE", 33, "virtual_delegates"),
    "typed_delegates": ("COMPONENT_CASE", 33, "compat_typed_delegates"),
    "monitor": ("COMPONENT_CASE", 37, "monitor_differential"),
    "gc_lifetime": ("COMPONENT_CASE", 35, "managed_gc_lifetime"),
    "numeric": ("COMPONENT_CASE", 16, "compat_numeric_test"),
    "calendar_exec": ("MANAGED_CASE", 42, "compat_calendar_exec"),
    "linq_exec": ("MANAGED_CASE", 40, "compat_linq_exec"),
}
SUITE_COUNTS = {
    isa_refs.SUITE: isa_refs.COUNT,
    isa_pointer_refs.SUITE: isa_pointer_refs.COUNT,
    **delegate_refs.SUITES,
    span_refs.SUITE: span_refs.COUNT,
    numeric_refs.SUITE: numeric_refs.COUNT,
    **{suite: keys for suite, (_, _, keys, _) in srm.SUITES.items()},
    "priority": 21087,
    "intrinsics": 28, "typed_strings": 3, "text": 9, "atomic": 19, "guid": 13, "family": 29,
    "dynamic_strings": 55, "span_slice": 14, "virtual_delegates": 11, "typed_delegates": 5,
    "numeric": 17, "monitor": 8, "gc_lifetime": 17, "calendar_exec": 3, "array_ops": 17, "linq_exec": 22,
}
CONTRACT = TESTS / "coverage"
FAMILY_TOTAL = 2160
EXPLICIT = {isa_refs.SUITE, isa_pointer_refs.SUITE, span_refs.SUITE, numeric_refs.SUITE,
            *srm.SUITES, *delegate_refs.SUITES}
PROBES = (srm, span_refs, numeric_refs, delegate_refs, isa_refs, isa_pointer_refs)
TRACED = {"priority", *EXPLICIT}


def probe_archives(folder):
    # A standalone Priority.dll candidate may reuse all previously reviewed
    # probes. Never mix a partial candidate probe set with the older batch.
    probes = [folder / m.ARCHIVE.name for m in PROBES]
    if folder != priority.ARCHIVE and not any(p.exists() for p in probes):
        return priority.ARCHIVE
    require(all(p.is_file() for p in probes), "incomplete explicit probe set")
    return folder


def traced_sites(priority_folder=priority.ARCHIVE):
    summary, rows = priority.archived(priority_folder)
    folder = probe_archives(priority_folder)
    for module in PROBES:
        probe = json.loads((folder / module.ARCHIVE.name).read_bytes())
        require(all(probe[k] == summary[k + "_sha256"] for k in ("native", "plain")),
                "different priority host batch")
    reports = srm.archived(folder / srm.ARCHIVE.name)
    traced = {suite: priority.bindings(record["sites"]) for suite, record in reports.items()}
    traced[span_refs.SUITE] = span_refs.bindings(folder / span_refs.ARCHIVE.name)
    traced[numeric_refs.SUITE] = numeric_refs.bindings(folder / numeric_refs.ARCHIVE.name)
    traced.update(delegate_refs.bindings(folder / delegate_refs.ARCHIVE.name))
    traced[isa_refs.SUITE] = priority.bindings(isa_refs.archived(folder / isa_refs.ARCHIVE.name))
    traced[isa_pointer_refs.SUITE] = priority.bindings(isa_pointer_refs.archived(folder / isa_pointer_refs.ARCHIVE.name))
    traced["priority"] = priority.bindings(rows)
    return traced


def archives():
    log = (TESTS / "windows-x64-typed.txt").read_text(encoding="utf-8")
    for name, (_, _, source) in SUITES.items():
        if name in ("intrinsics", "typed_strings", "atomic", "text"):
            require(len(re.findall(r"Test +#\d+: " + source + r" [ .]+Passed ", log)) == 1,
                    f"missing archived test: {name}")
    guid = (TESTS / "guid/README.txt").read_text(encoding="utf-8")
    data = hashlib.sha256()
    for path in (ROOT / "src/bcl/net10/guid.h", TESTS / "guid/guid_test.cpp",
                 TESTS / "guid/Program.cs", TESTS / "guid/Reference.csproj"):
        data.update(path.read_bytes() + b"\0")
    guid_record(guid, data.hexdigest())


def guid_record(report, source):
    # A historical pass in a different source snapshot must never validate this build.
    records = re.split(r"(?m)^sources +([a-f0-9]{64}) *$", report)
    matches = [rows for identity, rows in zip(records[1::2], records[2::2]) if identity == source]
    require(len(matches) == 1 and re.search(
        r"(?m)^10\.0\.14 +[0-9a-f-]+ +0 / 9235 +0 / 9235 *$", matches[0]),
        "unmatched Guid source set or missing component record")


def family_input(folder):
    summary = json.loads((folder / "protected.json").read_text(encoding="utf-8"))
    require(summary["version"] == PACK_VERSION, "protected version drift")
    require(summary["counts"]["members"] == FAMILY_TOTAL, "protected denominator drift")
    require(summary == json.loads((CONTRACT / "protected.json").read_text(encoding="utf-8")),
            "unknown protected baseline")
    for name, field in (("protected.jsonl", "jsonl_sha256"), ("protected.csv", "csv_sha256")):
        require(digest(folder / name) == summary[field], f"changed {name}")


def assignment(row):
    number = owner(row)
    area = ""
    if number == 49:
        if (row["assembly"], row["type"]) == ("System.Runtime", "System.ContextBoundObject"):
            number, area = 49, "remoting"
        elif (row["assembly"], row["type"]) == ("System.Threading.Thread", "System.LocalDataStoreSlot"):
            number, area = 37, "thread-local-storage"
        else:
            number, area = review(row)
    require(number != 49 or area in SPECIAL_CHECKS, "unclassified protected specialty")
    return task(number), area


def protected_fields(path):
    # Older copies of the original protected inventory predate the flags
    # table. The checked-in table remains tied to that exact inventory;
    # never infer storage from visibility or accept an unverified override.
    name = "protected-fields.jsonl"
    data = (CONTRACT / name).read_bytes().replace(b"\r\n", b"\n")
    require(hashlib.sha256(data).hexdigest() ==
            "8dfd0ef1dce018e19971d926013fc50fc7d01990ffb98bbf96957b03224cc291",
            "protected field table drift")
    supplied = path.with_name(name)
    if supplied.exists():
        require(supplied.read_bytes() == data, "changed protected field flags")
    rows = list(map(json.loads, data.splitlines()))
    by_token = {(r["assembly"], r["token"]): r for r in rows}
    require(len(rows) == len(by_token) == 61, "wrong protected field count")
    return by_token


def protected_semantics(path):
    name = "protected-semantics.tsv"
    data = (CONTRACT / name).read_bytes().replace(b"\r\n", b"\n")
    require(hashlib.sha256(data).hexdigest() ==
            "68b8796f02efdd4c0892faaacf8f056954c370edc588c1b823f0214996de0b30",
            "protected accessor table drift")
    supplied = path.with_name(name)
    if supplied.exists():
        require(supplied.read_bytes() == data, "changed protected accessor mapping")
    methods = defaultdict(list)
    for line in data.decode("ascii").splitlines():
        assembly, owner, method = line.split("\t")
        methods[assembly, owner].append(method)
    require(len(methods) == 120, "wrong protected property and event count")
    return methods


def inventory(path, family):
    items, identities, accessors = {}, {}, {}
    fields = protected_fields(path) if family else {}
    semantics = protected_semantics(path) if family else {}
    assigned = set()
    with path.open(encoding="utf-8") as stream:
        for row in map(json.loads, stream):
            assembly = row["assembly"]
            if row["kind"] == "assembly":
                identities[assembly] = row["identity"]
                continue
            if row["kind"] not in (*KINDS, "accessor"):
                continue
            key = (identities[assembly], *(row[k] for k in KEY[1:]))
            if row["kind"] == "accessor":
                accessors[key] = row["token"]
                continue
            require(key not in items, "duplicate indexed declaration")
            # Retain only the data needed to match exact keys.
            detail = row.get("flags") if row["kind"] == "field" else row.get("methods", ())
            if family and row["kind"] == "field":
                metadata = fields.pop((assembly, row["token"]), None)
                require(metadata and metadata["identity"] == identities[assembly] and
                        all(metadata[k] == row[k] for k in ("type", "name", "signature", "path", "visibility")),
                        "protected field identity mismatch")
                detail = metadata["flags"]
                access = {"Family": 4, "FamORAssem": 5, "PublicOnProtected": 6}
                require(detail & 7 == access[row["visibility"]], "protected field visibility mismatch")
            if family and row["kind"] in ("property", "event"):
                detail = tuple(semantics.pop((assembly, row["token"]), ()))
                require(detail, "missing protected semantics")
                for method in detail:
                    assigned.add((identities[assembly], row["type"], method))
            items[key] = (*assignment(row), row.get("visibility", ""), detail)
    require(not fields, "missing protected field declaration")
    if family:
        require(not semantics and len(assigned) == 162 and
                assigned == {(k[0], k[1], token) for k, token in accessors.items()},
                "wrong protected accessor assignment")
    require(len(items) == (FAMILY_TOTAL if family else TOTAL), "index denominator drift")
    return items, accessors


LINQ_DEFAULTS = {"FirstOrDefault", "LastOrDefault", "SingleOrDefault"}
LINQ_NUMERIC = {"Sum", "Min", "Max", "Average"}
LINQ_SINGLE = {"Any", "Count", "First", "Last", "Single", "LongCount", "ToArray",
               "TryGetNonEnumeratedCount"} | LINQ_DEFAULTS | LINQ_NUMERIC
LINQ_PAIR = {"Contains", "ElementAt", "ElementAtOrDefault", "SequenceEqual"} | LINQ_DEFAULTS


def validate_linq(row):
    # Preserve method type parameter !!0 in the definition. An index uses
    # Int32 even on the generic definition, unlike the supplied default.
    name = row["name"]
    generic = name not in LINQ_NUMERIC
    require(row["op"] == "28" and select(row) and
            row["instantiation"] == ("method<Int32>" if generic else ""),
            "wrong LINQ method instantiation")
    pair = row["caller"].endswith("(Int32,Int32)")
    header = "cc=10 arity=1" if generic else "cc=00 arity=0"
    element = "!!0" if generic else "Int32"
    result = {
        "Any": "Boolean", "Contains": "Boolean", "Count": "Int32", "LongCount": "Int64",
        "Average": "Double", "ToArray": "!!0[]", "SequenceEqual": "Boolean",
        "TryGetNonEnumeratedCount": "Boolean",
    }.get(name, element)
    parameters = [f"class [System.Runtime]System.Collections.Generic.IEnumerable`1<{element}>"]
    if name == "SequenceEqual":
        parameters.append(parameters[0])
    elif name == "TryGetNonEnumeratedCount":
        parameters.append("Int32&")
    elif pair:
        parameters.append("Int32" if name.startswith("ElementAt") else "!!0")
    expected = f"{header} required={len(parameters)} ({','.join(parameters)})->{result}"
    require(row["signature"] == expected, "wrong LINQ declaration")
    offset = {"SequenceEqual": "IL_000C", "ToArray": "IL_0008", "TryGetNonEnumeratedCount": "IL_000E"}
    require(row["site"] == offset.get(name, "IL_0007" if pair else "IL_0006"), "wrong LINQ call site")


def array_cases():
    """Expected overload for each public wrapper, including its failure cases."""
    cases = {}
    array = "class [System.Runtime]System.Array"
    integer = "Int32"

    def add(wrappers, name, parameters, result="Void"):
        generic = "!!0" in result or "!!0[]" in parameters
        header = "cc=10 arity=1" if generic else "cc=00 arity=0"
        signature = f"{header} required={len(parameters)} ({','.join(parameters)})->{result}"
        for wrapper in wrappers.split():
            cases["ArrayProbe::" + wrapper] = name, generic, signature

    add("Prefix CopyEmpty NullSource NullDestination", "Copy", (array, array, integer))
    add("Separate Overlap NullSourceRange NullDestinationRange", "Copy",
        (array, integer, array, integer, integer))
    add("ClearAll NullClear", "Clear", (array,))
    add("ClearRange ClearEmpty NullClearRange", "Clear", (array, integer, integer))
    for prefix, parameter in (("Reverse", "!!0[]"), ("ReverseArray", array)):
        add(f"{prefix}All {prefix}Null", "Reverse", (parameter,))
        add(f"{prefix}Range {prefix}Empty {prefix}NullRange", "Reverse", (parameter, integer, integer))
    add("EmptyIdentity", "Empty", (), "!!0[]")
    value = ("!!0[]", "!!0")
    add("FillAll FillNull", "Fill", value)
    add("FillRange FillEmpty FillNullRange", "Fill", value + (integer, integer))
    for prefix, name in (("Find", "IndexOf"), ("Last", "LastIndexOf")):
        add(f"{prefix}All {prefix}Null", name, value, integer)
        add(f"{prefix}Start {prefix}EmptyStart {prefix}NullStart", name, value + (integer,), integer)
        add(f"{prefix}Range {prefix}Empty {prefix}NullRange", name, value + (integer, integer), integer)
    return cases


ARRAY_CASES = array_cases()


COMPARISON = "valuetype [System.Runtime]System.StringComparison"
STRING_OVERLOADS = {
    "Latest": ("LastIndexOf", ("String", COMPARISON), "Int32"),
    "LatestFrom": ("LastIndexOf", ("String", "Int32", COMPARISON), "Int32"),
    "LatestPart": ("LastIndexOf", ("String", "Int32", "Int32", COMPARISON), "Int32"),
    "HasText": ("Contains", ("String", COMPARISON), "Boolean"),
    "HasOrdinalChar": ("Contains", ("Char", COMPARISON), "Boolean"),
    "SameInstance": ("Equals", ("String", COMPARISON), "Boolean"),
    "SameText": ("Equals", ("String", "String", COMPARISON), "Boolean"),
    "HeadChar": ("StartsWith", ("Char",), "Boolean"),
    "TailChar": ("EndsWith", ("Char",), "Boolean"),
    "Blank": ("IsNullOrWhiteSpace", ("String",), "Boolean"),
}


def validate_string(row):
    wrapper = row["caller"].removeprefix("Dynamic::")
    if wrapper not in STRING_OVERLOADS:
        return
    name, parameters, result = STRING_OVERLOADS[wrapper]
    static = wrapper in ("SameText", "Blank")
    flags = "00" if static else "20"
    signature = f"cc={flags} arity=0 required={len(parameters)} ({','.join(parameters)})->{result}"
    require(row["op"] == ("28" if static else "6F") and row["name"] == name and
            row["type"] == "System.String" and not row["instantiation"] and
            row["signature"] == signature, "wrong string overload")


def validate_array(row):
    require(row["caller"] in ARRAY_CASES, "unknown array wrapper")
    name, generic, signature = ARRAY_CASES[row["caller"]]
    require(row["op"] == "28" and row["type"] == "System.Array" and
            row["instantiation"] == ("method<Int32>" if generic else ""),
            "wrong array method instantiation")
    require(row["name"] == name and row["signature"] == signature,
            "wrong generic array definition" if generic else "expected non-generic array definition")


def select(row):
    suite, t, name, caller = (row[k] for k in ("suite", "type", "name", "caller"))
    if suite in TRACED:
        return True  # join() has already excluded all unexecuted and local sites.
    if suite == "linq_exec":
        return t == "System.Linq.Enumerable" and (
            (name in LINQ_SINGLE and caller == f"LinqCases::{name}(Int32)") or
            (name in LINQ_PAIR and caller == f"LinqCases::{name}(Int32,Int32)"))
    if suite == "dynamic_strings":
        return caller in {"Dynamic::" + method for method in (
            "Compare", "Join", "Unit", "Find", "Tail", "Slice", "JoinThree", "JoinFour",
            "FindFrom", "FindLast", "LastFrom", "FindRange", "LastRange",
            "RemoveFrom", "RemovePart", "InsertAt", "Left", "Right", "LeftUnit", "RightUnit",
            "Trim", "TrimHead", "TrimTail", "TrimUnit", "HeadUnit", "TailUnit",
            "Matches", "Includes", "HasUnit", "ReplaceText", "ReplaceUnit", "Display", "Prefix",
            "Suffix", "Ordinal", "Ordered", "Search", "SearchFrom", "OrdinalPart", "OrderedPart",
            "SearchPart", "JoinFourTail", *STRING_OVERLOADS
        )} and (t == "System.String" or (t, name) == ("System.Object", "ToString"))
    if suite == "span_slice":
        return t in ("System.Span`1", "System.ReadOnlySpan`1") and name in (
            "Slice", "get_Item", "get_IsEmpty", "get_Length", ".ctor")
    if suite == "array_ops":
        return t == "System.Array" and caller in ARRAY_CASES
    if suite in ("virtual_delegates", "typed_delegates"):
        if suite == "typed_delegates" and caller != "Program::<Main>$":
            return False
        if suite == "virtual_delegates" and (t, name) == ("System.Object", "Equals"):
            return caller == "Cases::ObjectEquals"
        if suite == "virtual_delegates" and t == "System.Delegate" and name in ("Clone", "GetInvocationList"):
            return caller.startswith("Cases::")
        return t == "System.Delegate" and name in (
            "Combine", "Remove", "RemoveAll", "op_Equality", "op_Inequality", "get_Target", "get_HasSingleTarget")
    if suite == "monitor":
        if t == "System.Threading.Thread":
            return name == "Interrupt" and caller == "Program::Interruptions"
        return t == "System.Threading.Monitor" and name in (
            "Enter", "Exit", "IsEntered", "TryEnter", "Pulse", "PulseAll", "Wait")
    if suite == "gc_lifetime":
        if caller.startswith("Generations"):
            return t == "System.GC" and name in ("GetGeneration", "get_MaxGeneration", "Collect",
                                                 "CollectionCount")
        if not caller.startswith("Reference"):
            return False
        # Exclude scheduling helpers (WaitForPendingFinalizers) and the
        # implicit Object.Finalize call. Neither runs on the native side.
        return name in {
            "System.GC": ("Collect", "SuppressFinalize", "ReRegisterForFinalize"),
            "System.WeakReference": (".ctor", "get_IsAlive"),
            "System.Runtime.InteropServices.GCHandle": ("Alloc", "AddrOfPinnedObject", "Free"),
            "System.Runtime.DependentHandle": (".ctor", "get_Target", "get_Dependent", "Dispose"),
        }.get(t, ())
    if suite == "numeric":
        return caller == "Program::Evaluate" and t in (
            "System.Int32", "System.Numerics.BitOperations", "System.Buffers.Binary.BinaryPrimitives")
    if suite == "calendar_exec":
        return (t, name) in {("System.DateTime", "IsLeapYear"), ("System.DateTime", "DaysInMonth"),
                             ("System.Globalization.ISOWeek", "GetWeeksInYear")}
    if suite == "atomic":
        return caller in ("Program::Sample32", "Program::Sample64") and t in (
            "System.Threading.Interlocked", "System.Threading.Volatile")
    if suite == "typed_strings":
        return t == "System.String" and caller in ("Strings::Length", "Strings::CharAt", "Strings::Equal")
    if suite == "text":
        return caller == "Reference::Main" and t == "System.String" and name in (
            "get_Chars", "get_Length", "Substring", "Concat", "CompareOrdinal", "Equals", "IndexOf", "Contains")
    if suite == "guid":
        if t != "System.Guid":
            return False
        if "g__ParseCase|" in caller:
            return name in ("Parse", "ParseExact", "TryParse", "TryParseExact")
        if "g__CheckValue|" in caller:
            return name in (".ctor", "ToByteArray", "TryWriteBytes", "CompareTo", "Equals", "ToString", "TryFormat")
        return name == ".ctor" and "(Byte[])" in row["signature"]
    if suite == "family":
        if t in ("System.Collections.CollectionBase", "System.Collections.ReadOnlyCollectionBase",
                 "System.Collections.DictionaryBase"):
            return name in (".ctor", "OnInsert", "OnInsertComplete", "OnValidate", "get_InnerList",
                            "get_List", "get_Dictionary", "get_InnerHashtable", "OnGet")
        return name in ("MemberwiseClone", "Sample", "ValidateBufferArguments", "ValidateCopyToArguments",
                        "Dispose", "OutStream", "CoreNewLine", "get_CanRaiseEvents", "get_DesignMode",
                        "get_Events", "GetService") or (name == ".ctor" and t == "System.IO.BinaryWriter")
    raise ValueError("unknown evidence suite")


def resolve(row, index):
    items, accessors = index
    require(row["flags"] == 0, "unexpected AssemblyRef flags")
    identity, t, name, signature = (row[k] for k in ("identity", "type", "name", "signature"))
    if row["suite"] in TRACED:
        return priority.resolve(row, index)
    if row["suite"] == "span_slice":
        require(row["instantiation"] == f"valuetype [System.Runtime]{t}<Int32>",
                "wrong span instantiation")
    elif row["suite"] == "linq_exec":
        validate_linq(row)
    elif row["suite"] == "array_ops":
        validate_array(row)
    else:
        require(not row.get("instantiation"), "unexpected instantiation")
        if row["suite"] == "dynamic_strings":
            validate_string(row)
    kind = "field" if row["op"] in ("7B", "7D") else "constructor" if name == ".ctor" else "method"
    getter = name.startswith("get_")
    if getter:
        access = identity, t, "accessor", name, signature
        prefix = {"cc=20 ": "cc=28 ", "cc=00 ": "cc=08 "}.get(signature[:6])
        require(access in accessors and prefix, "missing getter")
        # Preserve the instance flag, arguments, modifiers and return type.
        key = identity, t, "property", name[4:], prefix + signature[6:]
    else:
        key = identity, t, kind, name, signature
    require(key in items, f"unmatched MemberRef {key}")
    if getter and row["suite"] != "family":
        require(accessors[access] in items[key][3], "wrong property getter")
    return key


def index_rows(calls, public, family, priority_folder=priority.ARCHIVE):
    by_suite = defaultdict(dict)
    combined = public[0] | family[0], public[1] | family[1]
    traced = traced_sites(priority_folder)
    # Accessor resolution scans candidate declarations to validate MethodSemantics.
    # Narrow that scan to the exact assembly and declaring type, preserving every
    # overload as well as the distinct public and protected visibility checks.
    def by_owner(index):
        groups = defaultdict(dict)
        for key, detail in index[0].items():
            groups[key[:2]][key] = detail
        return groups

    all_owners = by_owner(combined)
    public_owners = by_owner(public)
    with (CONTRACT / "intrinsics.csv").open(encoding="utf-8", newline="") as stream:
        for r in csv.DictReader(stream):
            key = tuple(r[k] for k in KEY)
            require(key in public[0] and public[0][key][0] == r["task"] and
                    key not in by_suite["intrinsics"], "unknown or duplicate intrinsic")
            by_suite["intrinsics"][key] = ("Probe.cs", "", "", key[3], key[4], "")
    for row in calls:
        if not select(row):
            continue
        suite = row["suite"]
        if suite in traced:
            require(priority.site(row) in traced[suite], "priority site missing from native trace")
            if suite in ("priority", "base_refs", "delegate_protected"):
                owners, accessors = all_owners, combined[1]
            else:
                owners, accessors = public_owners, public[1]
            items = owners.get((row["identity"], row["type"]), {})
            key = resolve(row, (items, accessors))
        else:
            key = resolve(row, family if suite == "family" else public)
        site = tuple(row[k] for k in ("caller", "site", "op", "name", "signature", "instantiation"))
        if suite in traced:
            site = (site[0] + "#" + row["method"], *site[1:])
        # A single test can exercise a member multiple times. For the text
        # switch retain the last getter (payload, not operation dispatch).
        if suite == "text" or key not in by_suite[suite]:
            by_suite[suite][key] = site
    return by_suite


def read_evidence(path):
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.DictReader(stream))


def compare_candidate(previous, candidate):
    # A new explicit probe may be added alongside Priority.dll. Its
    # declaration count, host provenance and actual sites are checked before
    # this comparison. Existing sources must survive byte-for-byte.
    changing = {priority.SOURCE}
    for suite in EXPLICIT:
        label = SUITES[suite][2]
        # A probe may append declaration witnesses. Existing rows must
        # retain their original caller, signature, instantiation and IL
        # location even if the rebuilt module renumbers its MemberRefs.
        prior = [r for r in previous if r["source"] == label]
        incoming = [r for r in candidate if r["source"] == label]
        if len(incoming) > len(prior):
            require(all(r in incoming for r in prior), f"candidate replaced an existing explicit site: {label}")
            changing.add(label)

    def outside(rows):
        return [row for row in rows if row["source"] not in changing]

    def managed(rows):
        return {tuple(row[k] for k in KEY): row["task"] for row in rows if row["level"] == "MANAGED_CASE"}

    require(outside(previous) == outside(candidate), "candidate changed another evidence source")
    before, after = managed(previous), managed(candidate)
    changes = []
    for label, current, other in (("added", after, before), ("removed", before, after)):
        for key in sorted(current.keys() - other.keys()):
            changes.append([label, current[key], *key])
    return changes


def generate(surface, supplement, output, calls, *, candidate=None):
    check_input(surface)
    family_input(supplement)
    archives()
    public = inventory(surface / "surface.jsonl", False)
    family = inventory(supplement / "protected.jsonl", True)
    require(public[0].keys().isdisjoint(family[0]), "public/protected overlap")
    matches = index_rows(calls, public, family, candidate or priority.ARCHIVE)
    counts = {suite: len(rows) for suite, rows in matches.items()}
    expected = SUITE_COUNTS.copy()
    if candidate is not None:
        require(counts.get("priority", 0) > 0, "empty priority candidate")
        expected["priority"] = counts["priority"]
    require(counts == expected, "case inventory drift")
    managed = {k for s, rows in matches.items() if SUITES[s][0] == "MANAGED_CASE" for k in rows}
    components = {k for s, rows in matches.items() if SUITES[s][0] == "COMPONENT_CASE" for k in rows}
    print(f"Cases by suite {counts}, public managed {len(managed & public[0].keys())}, "
          f"protected managed {len(managed & family[0].keys())}, component only "
          f"{len(components - managed)}, overlap {len(managed & components)}")
    output.mkdir()
    grouped = defaultdict(Counter)
    detail = []
    for key, (number, area, visibility, _) in sorted(family[0].items()):
        reference = key in matches["family"]
        executed = key in managed
        detail.append([*key, visibility, number, area, "MANAGED_CASE" if executed else "NOT_RUN",
                       "REFERENCE_ONLY" if reference else ""])
        c = grouped[number, area if number == "TASK-049" else ""]
        c[key[2]] += 1
        c["reference"] += reference and not executed
        c["managed"] += executed
        c["total"] += 1
    write_csv(output / "family-members.csv", [*KEY, "visibility", "task", "review_area",
              "novaclr", "reference_case"], detail)
    write_csv(output / "family-tasks.csv", ["task", "specialty", *KINDS, "total", "novaclr_not_run",
              "reference_only"], ([*k, *(c[i] for i in KINDS), c["total"], c["total"] - c["managed"], c["reference"]]
                                  for k, c in sorted(grouped.items())))
    evidence = []
    for suite, rows in sorted(matches.items()):
        kind, number, source = SUITES[suite]
        for key, site in sorted(rows.items()):
            target, items = ("protected", family[0]) if key in family[0] else ("public", public[0])
            evidence.append([target, *key, items[key][0], kind, task(number), source, *site])
    write_csv(output / "evidence.csv", ["scope", *KEY, "task", "level", "case_task", "source",
              "caller", "site", "opcode", "member_ref", "call_signature", "instantiation"], evidence)
    if candidate is not None:
        changes = compare_candidate(read_evidence(CONTRACT / "evidence.csv"), read_evidence(output / "evidence.csv"))
        write_csv(output / "managed-changes.csv", ["change", "task", *KEY], changes)
        print("Managed key changes", sorted(Counter((r[0], r[1]) for r in changes).items()))
        print("Review candidate only. family-members.csv SHA256", digest(output / "family-members.csv"))
        return counts
    for name in ("family-tasks.csv", "evidence.csv"):
        require((output / name).read_text(encoding="utf-8") == (CONTRACT / name).read_text(encoding="utf-8"),
                f"case baseline changed: {name}")
    require(digest(output / "family-members.csv") ==
            "1905dfd2d830f2a449b341bbf0c6868cb0177d3dd23b0d2b70c2f32ee5d161cf",
            "protected assignment drift")
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--surface", type=Path, required=True)
    parser.add_argument("--family", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--candidate-priority", type=Path,
                        help="Generate separate review tables from a new priority.py capture")
    args = parser.parse_args()
    require(not args.out.exists(), "output already exists")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="novaclr-calls-") as tmp, (
            tempfile.TemporaryDirectory(dir=args.out.parent)) as staging:
        output = Path(staging) / "evidence"
        calls = call_sites(Path(tmp) / "build", args.candidate_priority or priority.ARCHIVE)
        generate(args.surface, args.family, output, calls, candidate=args.candidate_priority)
        output.rename(args.out)


if __name__ == "__main__":
    try:
        main()
    except (KeyError, ValueError, OSError, subprocess.SubprocessError) as error:
        if getattr(error, "stdout", None):
            print(error.stdout, file=sys.stderr)
        sys.exit(f"TASK-049 evidence rejected: {error}")


