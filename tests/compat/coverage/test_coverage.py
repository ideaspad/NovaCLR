"""Rebuild the assignment, match archived tables, and test negative controls."""

import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / "tools/compat/coverage"))
from assign import KEY, assign, bindings, check_input, digest, member_key, oracle, require
from owners import owner
from review import review
from test_protected import check as check_protected
from evidence import assignment, call_sites, family_input, generate, resolve, select
import replay


def reject(reason, function, *args):
    try:
        function(*args)
    except ValueError as error:
        require(reason in str(error), f"unexpected rejection: {error}")
        return
    raise AssertionError(f"accepted invalid input: {reason}")


def controls(work, surface):
    # Failed inputs never touch the trusted summary or detailed inventory.
    damaged = work / "damaged"
    damaged.mkdir()
    for field, value, error in (("version", "10.0.10", "version drift"),
                                ("assemblies", 166, "denominator drift"),
                                ("members", 52441, "denominator drift"),
                                ("surface_jsonl_sha256", "0"*64, "unknown surface baseline")):
        summary = json.loads((surface / "summary.json").read_text(encoding="utf-8"))
        level = summary["counts"] if field == "members" else summary
        level[field] = value
        (damaged / "summary.json").write_text(json.dumps(summary), encoding="utf-8")
        reject(error, check_input, damaged)
    item = dict(type="System.Math", kind="method", name="Abs",
                signature="cc=00 arity=0 required=1 (Int32)->Int32", token="06000001")
    seen = set()
    member_key("assembly", item, seen)
    reject("duplicate declaration", member_key, "assembly", dict(item, token="06000002"), seen)
    member_key("alternate assembly", item, seen)
    member_key("assembly", dict(item, signature="cc=00 arity=0 required=1 (Int64)->Int64"), seen)
    reference = "System.Runtime 10.0.0.0 B03F5F7F11D50A3A System.Math.Abs 00010808"
    reject("duplicate MemberRef", bindings, [reference, reference])
    reject("incomplete MemberRef", bindings, [reference])
    reject("AssemblyRef version", bindings, [reference.replace("10.0.", "11.0.")])
    reject("MemberRef signature", bindings, [reference.replace("00010808", "00020808")])
    # Match namespace components, not character prefixes. Verify mixed assemblies
    # and that an unknown type is made visible in the backlog.
    for assembly, name, method, expected in (
        ("System.Runtime", "System.IO.Stream", "Read", 44),
        ("System.Runtime", "System.IObservable`1", "Subscribe", 49),
        ("System.Runtime", "System.Reflection.Assembly", "Load", 24),
        ("System.Runtime", "System.Reflection.Assembly", "GetTypes", 36),
        ("System.Runtime", "System.Threading.Tasks.Task", "Run", 38),
        ("System.Runtime", "System.String", "Concat", 32),
        ("System.Runtime", "System.TimeZoneInfo+AdjustmentRule", "DateStart", 42),
        ("Unknown", "Future.Unclassified", "New", 49),
    ):
        require(owner(dict(assembly=assembly, type=name, name=method)) == expected,
                f"wrong assignment: {name}.{method}")
    require(review(dict(assembly="Unknown", type="Future.Unclassified")) == (49, "UNCLASSIFIED"),
            "unknown declarations must stay explicit")
    for assembly, name, expected in (
        ("Microsoft.VisualBasic.Core", "Microsoft.VisualBasic.FileIO.FileSystem", (44, "vb-file-io")),
        ("System.Drawing.Primitives", "System.Drawing.Color", (49, "drawing-colors")),
        ("System.Transactions.Local", "System.Transactions.Enlistment", (49, "transaction-enlistment")),
        ("System.Runtime", "System.Runtime.CompilerServices.ExtensionAttribute", (50, "compiler-attributes")),
    ):
        require(review(dict(assembly=assembly, type=name)) == expected, f"wrong specialty: {name}")


def check_tables(output):
    for name in ("tasks.csv", "groups.csv", "intrinsics.csv", "specialties.csv", "review.csv"):
        require((output / name).read_text(encoding="utf-8") == (HERE / name).read_text(encoding="utf-8"),
                f"unexpected table: {name}")
    require(digest(output / "members.csv") ==
            "c4ac13668f55fc3bef810b806f824199feeb21118d614e1e7935aecadcbaecaa",
            "member assignment drift")
    with (output / "intrinsics.csv").open(encoding="utf-8", newline="") as stream:
        indexed = {tuple(row[k] for k in KEY) for row in csv.DictReader(stream)}
    counts = Counter()
    areas = Counter()
    reviewed = Counter()
    unique = set()
    with (output / "members.csv").open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            key = tuple(row[k] for k in KEY)
            require(key not in unique, "duplicate output member")
            unique.add(key)
            expected = ("CASE_INDEXED", "TASK-016") if key in indexed else ("NOT_RUN", "")
            require((row["index"], row["case_task"]) == expected, "incorrect execution claim")
            if row["review_area"]:
                reviewed[row["assembly_identity"].partition(",")[0], row["type"].partition("+")[0],
                         row["task"], row["review_area"]] += 1
            if row["task"] == "TASK-049":
                require(row["review_area"] and row["review_area"] != "UNCLASSIFIED", "unclassified item")
                areas[row["review_area"]] += 1
            counts[row["index"]] += 1
    require(len(indexed) == 28 and counts == {"CASE_INDEXED": 28, "NOT_RUN": 52414},
            "member index drift")
    with (output / "review.csv").open(encoding="utf-8", newline="") as stream:
        expected_types = {(r["assembly"], r["outer_type"], r["task"], r["area"]): int(r["declarations"])
                          for r in csv.DictReader(stream)}
        require(dict(reviewed) == expected_types and reviewed.total() == 3512, "wrong review breakdown")
    with (output / "specialties.csv").open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            require(row["status"] == "NOT_RUN" and int(row["declarations"]) == areas[row["area"]],
                    "wrong specialty totals")
        require(areas.total() == 2709 and len(areas) == 33, "missing specialty")


def check_evidence(work, surface, family):
    damaged = work / "invalid-family"
    damaged.mkdir()
    source = (family / "protected.json").read_text(encoding="utf-8")
    for field, value, reason in (("members", 2159, "protected denominator drift"),
                                 ("version", "10.0.10", "protected version drift"),
                                 ("jsonl_sha256", "0"*64, "unknown protected baseline")):
        summary = json.loads(source)
        (summary["counts"] if field == "members" else summary)[field] = value
        (damaged / "protected.json").write_text(json.dumps(summary), encoding="utf-8")
        reject(reason, family_input, damaged)
    reject("unclassified", assignment, dict(assembly="Future", type="Future.NewType", name="F"))
    calls = call_sites(work / "case-build")
    output = work / "evidence"
    generate(surface, family, output, calls)
    observed = next(r for r in calls if r["suite"] == "priority")
    reject("priority site missing from native trace", generate, surface, family, work / "fake-site",
           [*calls, dict(observed, site="IL_1FFFFFFF")])
    # A getter needs the exact declaring scope, original method signature,
    # and for a public property its actual MethodSemantics link.
    row = next(r for r in calls if r["suite"] == "typed_strings" and r["name"] == "get_Length")
    key = row["identity"], "System.String", "property", "Length", "cc=28 arity=0 required=0 ()->Int32"
    method = row["identity"], "System.String", "accessor", "get_Length", row["signature"]
    index = {key: ("TASK-032", "", "", ["01"])}, {method: "01"}
    require(resolve(row, index) == key, "lost property getter")
    reject("wrong property getter", resolve, row, (index[0], {method: "02"}))
    reject("missing getter", resolve, dict(row, identity="Other"), index)
    reject("missing getter", resolve, dict(row, signature=row["signature"]+"[]"), index)
    reject("AssemblyRef flags", resolve, dict(row, flags=1), index)
    reject("unknown evidence suite", select, dict(row, suite="unknown"))
    span = next(r for r in calls if r["suite"] == "span_slice" and r["name"] == "get_Item")
    reject("wrong span instantiation", resolve,
           dict(span, instantiation=span["instantiation"].replace("Int32", "Byte")), index)
    readonly = next(r for r in calls if r["suite"] == "span_slice" and
                    r["name"] == "get_Item" and r["type"] == "System.ReadOnlySpan`1")
    require("modreq(" in readonly["signature"], "missing readonly modifier")
    reject("missing getter", resolve, dict(readonly, signature=span["signature"]), index)
    arrays = {r["caller"]: r for r in calls if r["suite"] == "array_ops" and select(r)}
    require(len(arrays) == 45, "lost array wrapper")
    require("ArrayProbe::CachedEmpty" not in arrays, "private array helper promoted")
    generic = arrays["ArrayProbe::ReverseAll"]
    plain = arrays["ArrayProbe::ReverseArrayAll"]
    require(generic["instantiation"] == "method<Int32>" and not plain["instantiation"],
            "array overloads not distinguished")
    for invalid in ("", "method<UInt32>", "method<Int32,Int32>"):
        reject("wrong array method instantiation", resolve, dict(generic, instantiation=invalid), index)
    reject("wrong array method instantiation", resolve, dict(plain, instantiation="method<Int32>"), index)
    reject("wrong generic array definition", resolve, dict(generic, signature=plain["signature"]), index)
    reject("wrong generic array definition", resolve,
           dict(generic, signature=generic["signature"].replace("!!0", "!0")), index)
    reject("expected non-generic", resolve, dict(plain, signature=generic["signature"]), index)
    for wrapper, old, new in (("EmptyIdentity", "!!0[]", "Int32[]"), ("FillAll", ",!!0", ",Int32"),
                              ("FindStart", ",Int32)", ",!!0)"), ("LastRange", "->Int32", "->Void")):
        sample = arrays["ArrayProbe::" + wrapper]
        reject("wrong generic array definition", resolve,
               dict(sample, signature=sample["signature"].replace(old, new)), index)
    reject("wrong generic array definition", resolve, dict(arrays["ArrayProbe::FindStart"],
           name="LastIndexOf"), index)
    invalid_string = next(r for r in calls if r["suite"] == "dynamic_strings" and
                          r["caller"] == "Dynamic::SameText" and r["type"] == "System.String")
    reject("wrong string overload", resolve, dict(invalid_string, caller="Dynamic::SameInstance"), index)
    reject("wrong string overload", resolve, dict(invalid_string, op="6F"), index)
    terminals = {r["caller"]: r for r in calls if r["suite"] == "linq_exec" and select(r)}
    require(len(terminals) == 22, "missing LINQ terminal")
    first = terminals["LinqCases::First(Int32)"]
    total = terminals["LinqCases::Sum(Int32)"]
    fallback = terminals["LinqCases::FirstOrDefault(Int32,Int32)"]
    single = terminals["LinqCases::FirstOrDefault(Int32)"]
    position = terminals["LinqCases::ElementAt(Int32,Int32)"]
    require(sum(r["instantiation"] == "method<Int32>" for r in terminals.values()) == 18,
            "wrong LINQ specialization count")
    for wrapper, old, new in (("LongCount(Int32)", "Int64", "Int32"),
                              ("Average(Int32)", "Double", "Int32"),
                              ("SequenceEqual(Int32,Int32)", "required=2", "required=1"),
                              ("ToArray(Int32)", "!!0[]", "Int32[]"),
                              ("TryGetNonEnumeratedCount(Int32)", "Int32&", "Int32")):
        sample = terminals["LinqCases::" + wrapper]
        reject("wrong LINQ declaration", resolve,
               dict(sample, signature=sample["signature"].replace(old, new)), index)
    reject("wrong LINQ declaration", resolve, dict(fallback, signature=single["signature"]), index)
    reject("wrong LINQ declaration", resolve,
           dict(position, signature=position["signature"].replace(",Int32)", ",!!0)")), index)
    reject("wrong LINQ declaration", resolve,
           dict(fallback, signature=fallback["signature"].replace(",!!0)", ",Int32)")), index)
    reject("wrong LINQ call site", resolve, dict(fallback, site=single["site"]), index)
    reject("wrong LINQ method instantiation", resolve, dict(first, instantiation="method<UInt32>"), index)
    reject("wrong LINQ method instantiation", resolve, dict(total, instantiation="method<Int32>"), index)
    reject("wrong LINQ declaration", resolve,
           dict(first, signature=first["signature"].replace("!!0", "Int32")), index)
    reject("wrong LINQ declaration", resolve,
           dict(total, signature=total["signature"].replace("Int32>", "Int64>")), index)
    reject("wrong LINQ declaration", resolve,
           dict(first, signature=first["signature"].replace("required=1", "required=2")), index)
    require(not select(dict(first, caller="LinqCases::Caught")), "catch counted as another direct call")
    require(not select(dict(row, suite="virtual_delegates", type="System.Object", name="GetType")),
            "untested delegate object method")
    require(not select(dict(row, suite="gc_lifetime", type="System.GC", name="WaitForPendingFinalizers",
                            caller="Reference::Main")), "scheduling helper promoted to case")
    from evidence import guid_record
    identity = "a" * 64
    history = f"sources  {'b' * 64}\n10.0.14  47f87616-cc44-40db-91db-a39140060003  0 / 9235  0 / 9235\n"
    current = f"sources  {identity}\n10.0.14  47f87616-cc44-40db-91db-a39140060003  0 / 9235  0 / 9235\n"
    guid_record(history + current, identity)
    for damaged in (current.replace("0 /", "1 /", 1), current.replace("10.0.14", "10.0.10"), current * 2):
        reject("unmatched Guid source set", guid_record, history + damaged, identity)
        reject("unmatched Guid source set", guid_record, damaged + history, identity)
    archive = list(replay.archived().values())
    replay.validate(archive[:1], [archive[0]["suite"]])
    reject("replay suite drift", replay.validate, archive[:1], [archive[1]["suite"]])
    reject("replay suite drift", replay.validate, archive[:1])
    reject("replay suite drift", replay.validate, archive[:-1])
    reject("replay suite drift", replay.validate, archive[:-1] + [archive[0]])
    for field, value, reason in (("runtime", "9.0.0", "replay version"),
                                 ("source_sha256", "0"*64, "source changed"),
                                 ("native_sha256", "0"*64, "invalid replay digest"),
                                 ("exit_code", "1", "missing native pass"),
                                 ("result", "reference only", "missing native pass"),
                                 ("reference", "source", "wrong reference subject")):
        reject(reason, replay.validate, [dict(archive[0], **{field: value}), *archive[1:]])
    reject("missing native result", replay.capture, "span_slice", None,
           "Microsoft .NET 10.0.14 span_slice 864 rows")
    # Changing the reference subject must not promote it to a managed test.
    reject("case inventory drift", generate, surface, family, work / "missing-calls",
           [r for r in calls if r["suite"] != "family"])
    with (output / "family-members.csv").open(encoding="utf-8", newline="") as stream:
        rows = list(csv.DictReader(stream))
    require(len({tuple(r[k] for k in KEY) for r in rows}) == len(rows) == 2160,
            "duplicate protected member")
    executed = {tuple(r[k] for k in KEY) for r in rows if r["novaclr"] == "MANAGED_CASE"}
    require(len(executed) == 215 and sum(r["novaclr"] == "NOT_RUN" for r in rows) == 1945,
            "unexpected protected execution")
    handles = {"System.Runtime.InteropServices." + name for name in ("SafeHandle", "CriticalHandle")}
    handle_bases = {"Microsoft.Win32.SafeHandles." + name + suffix
                    for name in ("SafeHandle", "CriticalHandle")
                    for suffix in ("MinusOneIsInvalid", "ZeroOrMinusOneIsInvalid")}
    fields = {key[1:] for key in executed if key[2] == "field"}
    require(fields == {(owner, "field", "handle", "IntPtr") for owner in handles} |
                      {("System.MissingMemberException", "field", name, signature)
                       for name, signature in (("ClassName", "String"), ("MemberName", "String"),
                                               ("Signature", "Byte[]"))},
            "unexpected protected field")
    loader = "System.Runtime.Loader.AssemblyLoadContext"
    memory = "System.Buffers.MemoryManager`1"
    require({k[1:4] for k in executed if k[2] == "event"} ==
            {("System.Exception", "event", "SerializeObjectState")}, "unexpected protected event")
    require(sum(k[1] == memory and k[3] == "CreateMemory" for k in executed) == 2,
            "lost a MemoryManager.CreateMemory overload")
    binder = "System.Runtime.CompilerServices.CallSiteBinder"
    delegates = ("System.Delegate", "System.MulticastDelegate")
    virtuals = {(owner, "method", operation) for owner in delegates
                for operation in ("CombineImpl", "GetMethodImpl", "RemoveImpl")}
    virtuals.add(("System.Delegate", "method", "DynamicInvokeImpl"))
    require({key[1:4] for key in executed if key[2] == "property"} == {
        ("System.Diagnostics.TraceListener", "property", "NeedIndent"),
        ("System.Data.Common.DbException", "property", "DbBatchCommand"),
    }, "unexpected protected property")
    methods = {key[1:4] for key in executed if key[2] == "method"}
    conversions = {"TryConvert" + direction + mode for direction in ("From", "To")
                   for mode in ("Checked", "Saturating", "Truncating")}
    number = "System.Numerics.INumberBase`1"
    handle_methods = {(owner, "method", name) for owner in handles for name in ("SetHandle", "Dispose")}
    require(methods == virtuals | handle_methods | {(number, "method", name) for name in conversions} |
                       {("System.Diagnostics.TraceListener", "method", "WriteIndent"),
                        ("System.Object", "method", "MemberwiseClone"),
                        ("System.Object", "method", "Finalize"),
                        ("System.Xml.Schema.XmlSchemaValidationException", "method", "SetSourceObject"),
                        (loader, "method", "Load"), (loader, "method", "LoadUnmanagedDll"),
                        (loader, "method", "LoadUnmanagedDllFromPath"), (loader, "method", "Finalize"),
                        (memory, "method", "CreateMemory"), (memory, "method", "Dispose"),
                        (memory, "method", "TryGetArray"), (binder, "method", "CacheTarget")}, "unexpected protected method")
    serialization = ("cc=20 arity=0 required=2 (class [System.Runtime]System.Runtime.Serialization.SerializationInfo,"
                     "valuetype [System.Runtime]System.Runtime.Serialization.StreamingContext)->Void")
    constructors = [key for key in executed if key[2:4] == ("constructor", ".ctor")]
    serializable = [key for key in constructors if key[4] == serialization]
    dynamic = [key for key in constructors if key[1].startswith("System.Dynamic.")]
    require({key[4] for key in constructors if key[1] == loader} ==
            {"cc=20 arity=0 required=0 ()->Void", "cc=20 arity=0 required=1 (Boolean)->Void"},
            "unexpected protected loader constructor")
    require({key[1] for key in constructors if key not in serializable and key not in dynamic
             and key[1] != loader} == {*handles, *handle_bases, "System.ValueType", "System.Enum",
                                      "System.StringComparer",
                                      "System.FormattableString", memory, binder, *delegates,
                                      "System.Diagnostics.TraceListener",
                                      "System.Runtime.CompilerServices.CustomConstantAttribute"},
            "unexpected protected constructor")
    require(len(constructors) == 177 and len(serializable) == 142 and len(dynamic) == 14 and
            set(serializable).isdisjoint(dynamic), "wrong protected constructor family")
    require(len({r["task"] for r in rows}) == 24 and
            sum(r["task"] == "TASK-049" for r in rows) == 98, "task split drift")
    with (output / "evidence.csv").open(encoding="utf-8", newline="") as stream:
        entries = list(csv.DictReader(stream))
    hooks = [r for r in entries if r["scope"] == "protected" and r["type"] == number]
    require(len(hooks) == 6 and {r["name"] for r in hooks} == conversions and
            all(r["task"] == "TASK-034" and r["level"] == "MANAGED_CASE" and
                r["source"] == "compat_priority" and r["opcode"] == "28" and
                r["caller"].startswith("INumericHooks`1::") and
                r["signature"] == "cc=10 arity=1 required=2 " + (
                    "(!!0,!0&)->Boolean" if r["name"].startswith("TryConvertFrom") else "(!0,!!0&)->Boolean")
                for r in hooks), "invalid numeric conversion hook")
    lifetime = [r for r in entries if r["scope"] == "protected" and r["type"] in handles | handle_bases]
    require(len(lifetime) == 12 and
            all(r["task"] == "TASK-035" and r["level"] == "MANAGED_CASE" and
                r["source"] == "compat_priority" and r["opcode"] == ("7B" if r["kind"] == "field" else "28") and
                r["caller"].startswith(("HandleLifetime32Cases+", "Referents32Cases+"))
                for r in lifetime), "invalid handle lifetime witness")
    derived = [r for r in entries if r["scope"] == "protected" and
               r["caller"].startswith("Exceptions29Cases+")]
    require(len(derived) == 2 and
            all(r["task"] == "TASK-047" and r["level"] == "MANAGED_CASE" and
                r["source"] == "compat_priority" and r["opcode"] == "28" for r in derived) and
            {(r["type"], r["member_ref"], r["call_signature"], r["caller"].split("#")[0], r["site"])
             for r in derived} == {
                ("System.Data.Common.DbException", "get_DbBatchCommand",
                 "cc=20 arity=0 required=0 ()->class [System.Data.Common]System.Data.Common.DbBatchCommand",
                 "Exceptions29Cases+Provider::Empty", "IL_0001"),
                ("System.Xml.Schema.XmlSchemaValidationException", "SetSourceObject",
                 "cc=20 arity=0 required=1 (Object)->Void", "Exceptions29Cases+Validation::Set", "IL_0002"),
            }, "invalid derived exception witness")

    def keys(level):
        return {tuple(r[k] for k in KEY) for r in entries if r["level"] == level}
    protected = {tuple(r[k] for k in KEY) for r in rows if r["reference_case"] == "REFERENCE_ONLY"}
    require(len(protected) == 29 and protected == keys("REFERENCE_ONLY"), "lost reference case")
    managed = keys("MANAGED_CASE")
    components = keys("COMPONENT_CASE")
    # Each serialization witness is a derived constructor calling its base
    # with the two serialization arguments, not an allocation at the wrapper.
    serialization_calls = [row for row in entries if tuple(row[k] for k in KEY) in serializable]
    require(len(serialization_calls) == 142 and
            Counter(row["task"] for row in serialization_calls) == {
                "TASK-030": 46, "TASK-033": 2, "TASK-036": 4, "TASK-037": 8, "TASK-038": 3, "TASK-039": 1,
                "TASK-041": 4, "TASK-043": 9, "TASK-044": 10, "TASK-045": 11, "TASK-046": 6, "TASK-047": 28,
                "TASK-048": 2, "TASK-049": 8} and
            all(row["level"] == "MANAGED_CASE" and row["scope"] == "protected" and
                row["opcode"] == "28" and row["member_ref"] == ".ctor" and
                row["call_signature"] == serialization and "::.ctor#" in row["caller"]
                for row in serialization_calls), "serialization constructor witness drift")
    added = {r["type"]: r["caller"].split("#")[0] for r in serialization_calls
             if r["caller"].startswith("Exception26Cases+")}
    require(added == {
        "System.ComponentModel.LicenseException": "Exception26Cases+LicenseCopy::.ctor",
        "System.Data.Common.DbException": "Exception26Cases+ProviderError::.ctor",
        "System.Net.NetworkInformation.NetworkInformationException": "Exception26Cases+NetworkCopy::.ctor",
    }, "wrong derived serialization caller")
    listener = [r for r in entries if r["type"] == "System.Diagnostics.TraceListener" and
                r["scope"] == "protected"]
    require(len(listener) == 4 and
            all(r["task"] == "TASK-048" and r["level"] == "MANAGED_CASE" and
                r["source"] == "compat_priority" and r["opcode"] == ("6F" if r["name"] == "WriteIndent" else "28")
                for r in listener) and
            {(r["kind"], r["name"], r["member_ref"], r["call_signature"], r["caller"].split("#")[0])
             for r in listener} == {
                ("constructor", ".ctor", ".ctor", "cc=20 arity=0 required=0 ()->Void",
                 "Health32Cases+Sink::.ctor"),
                ("constructor", ".ctor", ".ctor", "cc=20 arity=0 required=1 (String)->Void",
                 "Platform23Cases+Capture::.ctor"),
                ("property", "NeedIndent", "set_NeedIndent", "cc=20 arity=0 required=1 (Boolean)->Void",
                 "Health32Cases+Sink::Indent"),
                ("method", "WriteIndent", "WriteIndent", "cc=20 arity=0 required=0 ()->Void",
                 "Health32Cases+Sink::Indent")}, "invalid derived TraceListener witness")
    operators = [r for r in entries if r["source"] == "compat_priority_decimal_operator_refs"]
    types = ("Byte", "Char", "Int16", "Int64", "SByte", "UInt16", "UInt32", "UInt64")
    result = "valuetype [System.Runtime]System.Decimal"
    signatures = {("op_Implicit", f"cc=00 arity=0 required=1 ({t})->{result}") for t in types}
    signatures.add(("op_UnaryPlus", f"cc=00 arity=0 required=1 ({result})->{result}"))
    require({(r["name"], r["signature"]) for r in operators} == signatures and
            all(r["type"] == "System.Decimal" and r["opcode"] == "28" and r["task"] == "TASK-034"
                for r in operators), "invalid decimal operator witness")
    platform = [r for r in entries if r["source"] == "compat_priority_platform_refs"]
    require(Counter((r["type"], r["task"]) for r in platform) ==
            {("System.Runtime.InteropServices.OSPlatform", "TASK-043"): 3,
             ("System.OperatingSystem", "TASK-048"): 1, ("System.Version", "TASK-048"): 4} and
            all(r["opcode"] == "28" and r["signature"].startswith("cc=20 arity=0 required=")
                for r in platform), "invalid platform witness")
    decimals = [r for r in entries if r["source"] == "compat_priority_decimal_refs"]
    constants = ("Zero", "One", "MinusOne", "MaxValue", "MinValue")
    require(len(decimals) == 5 and {r["name"] for r in decimals} == set(constants) and
            all(r["type"] == "System.Decimal" and r["task"] == "TASK-034" and
                r["scope"] == "public" and r["kind"] == "field" and r["opcode"] == "7E" and
                r["signature"] == "valuetype [System.Runtime]System.Decimal" and
                r["caller"] == f"DecimalRefs::{r['name']}#{0x06000001 + constants.index(r['name']):08X}"
                for r in decimals), "invalid decimal load witness")
    contract = [r for r in entries if r["source"] == "compat_priority_contract_refs"]
    require(len(contract) == 1 and contract[0]["task"] == "TASK-030" and
            contract[0]["type"] == "System.Runtime.CompilerServices.ContractHelper" and
            contract[0]["name"] == "TriggerFailure" and
            contract[0]["caller"] == "ContractCases::ListenerFailure#06000002" and
            contract[0]["site"] == "IL_003D" and contract[0]["opcode"] == "28",
            "invalid contract listener witness")
    bases = [r for r in entries if r["source"] == "compat_priority_base_refs"]
    require({(r["type"], r["caller"].split("#")[0]) for r in bases} ==
            {("System.ValueType", "ValueTypeBase::Exercise"), ("System.Enum", "EnumBase+Inside::Exercise")} and
            all(r["scope"] == "protected" and r["kind"] == "constructor" and r["opcode"] == "28"
                for r in bases), "invalid protected base constructor witness")
    protected_calls = [r for r in entries if r["source"] == "compat_priority_delegate_protected"
                       and r["scope"] == "protected"]
    require(len(protected_calls) == 11 and
            all(r["caller"].startswith("Callback+Nested::") and r["type"] in delegates and
                r["opcode"] == ("28" if r["kind"] == "constructor" else "6F") for r in protected_calls),
            "invalid nested delegate witness")
    require(len(managed) == 30434 and len(components) == 88 and len(managed & components) == 87 and
            (managed & protected) == (executed & protected) and len(managed & protected) == 1 and
            not components & protected, "mixed test subjects")
    require(sum(r["type"] == "System.Threading.Thread" and r["name"] == "Interrupt" and
                r["level"] == "COMPONENT_CASE" and r["caller"] == "Program::Interruptions"
                for r in entries) == 1, "wrong thread interruption case")
    require(len({r["signature"] for r in entries if r["type"] == "System.Delegate" and
                 r["name"] == "Combine" and r["level"] == "MANAGED_CASE"}) == 3,
            "lost Delegate.Combine overload")
    require(sum(r["name"] in ("Trim", "TrimStart", "TrimEnd") and r["type"] == "System.String"
                and r["source"] == "compat_dynamic_strings" for r in entries) == 6,
            "lost String trim overload")
    require(sum(r["type"] == "System.Array" and r["source"] == "compat_array_ops" and
                r["instantiation"] == "method<Int32>" for r in entries) == 11,
            "array MethodSpec count changed")
    require({r["level"] for r in entries if r["type"] == "System.Delegate" and r["name"] == "RemoveAll"}
            == {"MANAGED_CASE", "COMPONENT_CASE"}, "missing RemoveAll execution layer")
    print("TASK-049 protected task assignment, evidence separation and rejection controls OK")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--surface", type=Path, help="existing TASK-013 result, otherwise rebuild")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="novaclr-coverage-") as tmp:
        work = Path(tmp)
        surface = args.surface or work / "surface"
        if not args.surface:
            subprocess.run([sys.executable, "-B", ROOT / "tools/compat/surface/run.py",
                            "--out", surface], check=True, timeout=480)
        controls(work, surface)
        output = work / "tables"
        output.mkdir()
        assign(surface, output, oracle())
        check_tables(output)
        check_protected(work / "protected-test", surface)
        check_evidence(work, surface, work / "protected-test/family")
    print("TASK-049 public declaration assignment and rejection controls OK")


if __name__ == "__main__":
    main()
