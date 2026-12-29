"""Check virtual assembly resource dispatch against the pinned .NET 10 implementation."""

import argparse
from collections import Counter
import hashlib
from pathlib import Path
import shutil
import tempfile

from private_resources import build
from stream_types import check, core_library, oracle, PINS, reject
from verify import INPUTS, PROJECT, run


DLL = "ManifestDispatch.dll"
CASES = {"Local": 31, "Cross": 63, "Global": 31, "Nulls": 15, "Culture": 15, "Lifetime": 15,
         "Resolver": 127, "Direct": 15, "Namespaces": 63}
ENTRY = "060085E5"
SINGLE = "060085E6"
NAMESPACE = "0600087B"
ENTRY_NAME = "System.Reflection.RuntimeAssembly::GetManifestResourceStream"
ROOTS = {ENTRY: ENTRY_NAME, SINGLE: ENTRY_NAME, NAMESPACE: "System.RuntimeType::get_Namespace"}
SITES = {
    ENTRY: {"Local": 4, "Cross": 4, "Global": 4, "Nulls": 4, "Culture": 3, "Lifetime": 1,
            "Resolver": 4, "Namespaces": 1},
    SINGLE: {"Cross": 2, "Global": 1, "Culture": 2, "Lifetime": 3, "Resolver": 5, "Direct": 5, "Namespaces": 1},
    NAMESPACE: {"Global": 1, "Namespaces": 5},
}
# Check the exact pinned IL, including original MemberRef/MethodSpec operands,
# constrained value-type calls, virtual declarations and actual target MethodDefs.
EDGES = {
    (ENTRY, "IL_0009", "06000C99"): ("06000C99", "System.ArgumentNullException::ThrowIfNull", 15),
    ("06000C99", "IL_0004", "06000C9D"): ("06000C9D", "System.ArgumentNullException::Throw", 5),
    (ENTRY, "IL_0029", "060009EF"): ("060009EF", "System.String::Concat", 30),
    (ENTRY, "IL_0031", "0600194D"): ("0600194D", "System.MemoryExtensions::AsSpan", 90),
    (ENTRY, "IL_003E", "0600194D"): ("0600194D", "System.MemoryExtensions::AsSpan", 90),
    (ENTRY, "IL_0038", "0A0001F0"): ("06001CD7", "System.ReadOnlySpan`1::.ctor", 90),
    (ENTRY, "IL_0043", "060009F3"): ("060009F3", "System.String::Concat", 90),
    ("0600194D", "IL_000E", "060009BF"): ("060009BF", "System.String::GetRawStringData", 180),
    ("0600194D", "IL_0014", "060009E2"): ("060009E2", "System.String::get_Length", 180),
    ("0600194D", "IL_0019", "0A0001F5"): ("06001CD8", "System.ReadOnlySpan`1::.ctor", 180),
    ("060009EF", "IL_0001", "060009BC"): ("060009BC", "System.String::IsNullOrEmpty", 30),
    ("060009EF", "IL_0009", "060009BC"): ("060009BC", "System.String::IsNullOrEmpty", 25),
    ("060009EF", "IL_0019", "060009BC"): ("060009BC", "System.String::IsNullOrEmpty", 5),
    ("060009BC", "IL_0004", "060009E2"): ("060009E2", "System.String::get_Length", 160),
    ("060009F3", "IL_0023", "06000966"): ("06000966", "System.String::FastAllocateString", 90),
    ("060009F3", "IL_0030", "060009E2"): ("060009E2", "System.String::get_Length", 90),
    ("060009F3", "IL_0035", "0A000133"): ("06001E78", "System.Span`1::.ctor", 90),
    ("06000966", "IL_0000", "2B0001BE"): ("06008170", "System.Runtime.CompilerServices.TypeHandle::TypeHandleOf", 90),
    ("06000966", "IL_0008", "0600816E"): ("0600816E", "System.Runtime.CompilerServices.TypeHandle::AsMethodTable", 90),
    ("06008170", "IL_0005", "06000A81"): ("06000A81", "System.Type::GetTypeFromHandle", 90),
    ("06008170", "IL_000A", "06000B0D"): ("060008C0", "System.RuntimeType::get_TypeHandle", 90),
    ("06008170", "IL_000F", "060006FD"): ("060006FD", "System.RuntimeTypeHandle::ToIntPtr", 90),
    ("06008170", "IL_0014", "0600816B"): ("0600816B", "System.Runtime.CompilerServices.TypeHandle::.ctor", 90),
    ("060008C0", "IL_0001", "06000706"): ("06000706", "System.RuntimeTypeHandle::.ctor", 90),
    ("060006FD", "IL_0002", "06000705"): ("06000705", "System.RuntimeTypeHandle::get_Value", 90),
    ("06001CE5", "IL_0008", "0A000763"): ("06001E7A", "System.Span`1::get_Length", 270),
    ("06001CE5", "IL_0023", "2B0004B7"): ("0600036B", "System.Buffer::Memmove", 270),
    ("06001E8B", "IL_0023", "0A000764"): ("06001E78", "System.Span`1::.ctor", 180),
    ("0600036B", "IL_001C", "06001EAB"): ("06001EAB", "System.SpanHelpers::Memmove", 270),
    ("060085E5", "IL_0015", "06000A85"): ("0600087B", "System.RuntimeType::get_Namespace", 105),
    ("0600087B", "IL_0001", "06000850"): ("06000850", "System.RuntimeType::get_Cache", 135),
    ("06000850", "IL_0024", "06000851"): ("06000851", "System.RuntimeType::InitializeCache", 190),
    ("06000851", "IL_0010", "06000706"): ("06000706", "System.RuntimeTypeHandle::.ctor", 190),
    ("06000851", "IL_0018", "0600073C"): ("0600073C", "System.RuntimeTypeHandle::GetGCHandle", 190),
    ("0600073C", "IL_0001", "060006F5"): ("060006F5", "System.RuntimeTypeHandle::GetNativeHandle", 190),
    ("060006F5", "IL_0001", "060006F6"): ("060006F6", "System.RuntimeTypeHandle::GetRuntimeTypeChecked", 190),
    ("060006F5", "IL_0006", "06000706"): ("06000706", "System.RuntimeTypeHandle::.ctor", 190),
    ("0600073C", "IL_0009", "060083BF"): ("060083BF", "System.Runtime.CompilerServices.QCallTypeHandle::.ctor", 190),
    ("060083BF", "IL_000E", "06000705"): ("06000705", "System.RuntimeTypeHandle::get_Value", 190),
    ("06000851", "IL_002A", "06003E1F"): ("06003E1F", "System.Threading.Interlocked::CompareExchange", 190),
    ("06000851", "IL_0045", "06007AAA"): ("06007AAA", "System.Runtime.InteropServices.GCHandle::InternalGet", 190),
    ("06000851", "IL_0054", "060008FF"): ("060008FF", "System.RuntimeType+RuntimeTypeCache::.ctor", 190),
    ("060008FF", "IL_0001", "060006ED"): ("060006ED", "System.Object::.ctor", 190),
    ("060008FF", "IL_0016", "06000723"): ("06000723", "System.RuntimeTypeHandle::GetModule", 190),
    ("060008FF", "IL_001B", "06008767"): ("06008767", "System.Reflection.RuntimeModule::get_RuntimeType", 190),
    ("06008767", "IL_000C", "06000810"): ("06000810", "System.ModuleHandle::GetModuleType", 80),
    ("06000810", "IL_0004", "060083BB"): ("060083BB", "System.Runtime.CompilerServices.QCallModule::.ctor", 80),
    ("060083BB", "IL_000F", "06008781"): ("06008781", "System.Reflection.RuntimeModule::GetUnderlyingNativeHandle", 80),
    ("06000810", "IL_000B", "2B00018E"): ("060083B6", "System.Runtime.CompilerServices.ObjectHandleOnStack::Create", 80),
    ("060083B6", "IL_0006", "060083B5"): ("060083B5", "System.Runtime.CompilerServices.ObjectHandleOnStack::.ctor", 175),
    ("060008FF", "IL_0021", "06000B35"): ("06000B35", "System.Type::op_Equality", 190),
    ("0600087B", "IL_0006", "06000909"): ("06000909", "System.RuntimeType+RuntimeTypeCache::GetNamespace", 135),
    ("06000909", "IL_000E", "06000B42"): ("06000B42", "System.Type::GetRootElementType", 95),
    ("06000B42", "IL_000C", "06000AA2"): ("06000AA2", "System.Type::get_HasElementType", 95),
    ("06000AA2", "IL_0001", "06000AA3"): ("060008D5", "System.RuntimeType::HasElementTypeImpl", 95),
    ("060008D5", "IL_0001", "0600070F"): ("0600070F", "System.RuntimeTypeHandle::HasElementType", 95),
    ("0600070F", "IL_0001", "06000895"): ("06000895", "System.RuntimeType::GetCorElementType", 95),
    ("06000895", "IL_0001", "0600084D"): ("0600084D", "System.RuntimeType::GetNativeTypeHandle", 190),
    ("0600084D", "IL_0006", "0600816B"): ("0600816B", "System.Runtime.CompilerServices.TypeHandle::.ctor", 380),
    ("06000895", "IL_0009", "06008172"): ("06008172", "System.Runtime.CompilerServices.TypeHandle::GetCorElementType", 190),
    ("06000895", "IL_0010", "060005E0"): ("060005E0", "System.GC::KeepAlive", 190),
    ("06000909", "IL_0015", "06000AA0"): ("0600089E", "System.RuntimeType::get_IsFunctionPointer", 95),
    ("0600089E", "IL_0001", "0600070E"): ("0600070E", "System.RuntimeTypeHandle::IsFunctionPointer", 95),
    ("0600070E", "IL_0001", "06000895"): ("06000895", "System.RuntimeType::GetCorElementType", 95),
    ("06000909", "IL_0026", "06000A8B"): ("06000A8B", "System.Type::get_IsNested", 190),
    ("06000A8B", "IL_0001", "06008500"): ("060008A5", "System.RuntimeType::get_DeclaringType", 190),
    ("060008A5", "IL_0001", "06000850"): ("06000850", "System.RuntimeType::get_Cache", 285),
    ("06000850", "IL_0013", "06007AAA"): ("06007AAA", "System.Runtime.InteropServices.GCHandle::InternalGet", 230),
    ("060008A5", "IL_0006", "0600090C"): ("0600090C", "System.RuntimeType+RuntimeTypeCache::GetEnclosingType", 285),
    ("0600090C", "IL_0007", "06000B35"): ("06000B35", "System.Type::op_Equality", 285),
    ("0600090C", "IL_000F", "0600090D"): ("0600090D", "System.RuntimeType+RuntimeTypeCache::GetRuntimeType", 190),
    ("0600090C", "IL_0014", "0600074F"): ("0600074F", "System.RuntimeTypeHandle::GetDeclaringType", 190),
    ("0600074F", "IL_0007", "0600084D"): ("0600084D", "System.RuntimeType::GetNativeTypeHandle", 190),
    ("0600074F", "IL_000F", "0600816D"): ("0600816D", "System.Runtime.CompilerServices.TypeHandle::get_IsTypeDesc", 190),
    ("0600074F", "IL_0041", "0600084E"): ("0600084E", "System.RuntimeType::GetUnderlyingNativeHandle", 190),
    ("0600074F", "IL_0057", "060006FA"): ("060006FA", "System.RuntimeTypeHandle::GetRuntimeTypeFromHandle", 95),
    ("060006FA", "IL_0003", "0600816B"): ("0600816B", "System.Runtime.CompilerServices.TypeHandle::.ctor", 95),
    ("060006FA", "IL_000A", "0600816D"): ("0600816D", "System.Runtime.CompilerServices.TypeHandle::get_IsTypeDesc", 95),
    ("060006FA", "IL_0013", "0600816E"): ("0600816E", "System.Runtime.CompilerServices.TypeHandle::AsMethodTable", 95),
    ("060006FA", "IL_001D", "06008166"): ("06008166", "System.Runtime.CompilerServices.MethodTableAuxiliaryData::get_ExposedClassObject", 95),
    ("060006FA", "IL_0035", "060006F9"): ("060006F9", "System.RuntimeTypeHandle::GetRuntimeTypeFromHandleSlow", 95),
    ("060006F9", "IL_0005", "2B00018E"): ("060083B6", "System.Runtime.CompilerServices.ObjectHandleOnStack::Create", 95),
    ("0600074F", "IL_005D", "060005E0"): ("060005E0", "System.GC::KeepAlive", 95),
    ("0600090C", "IL_003F", "06000A81"): ("06000A81", "System.Type::GetTypeFromHandle", 285),
    ("0600090C", "IL_0044", "06000B35"): ("06000B35", "System.Type::op_Equality", 285),
    ("06000A8B", "IL_0007", "06000B36"): ("06000B36", "System.Type::op_Inequality", 190),
    ("06000B36", "IL_0002", "06000B35"): ("06000B35", "System.Type::op_Equality", 190),
    ("06000909", "IL_001F", "06008500"): ("060008A5", "System.RuntimeType::get_DeclaringType", 95),
    ("0600090C", "IL_0025", "06000A81"): ("06000A81", "System.Type::GetTypeFromHandle", 95),
    ("06000909", "IL_0033", "060008D3"): ("060008D3", "System.RuntimeType::GetRuntimeModule", 95),
    ("060008D3", "IL_0001", "06000723"): ("06000723", "System.RuntimeTypeHandle::GetModule", 95),
    ("06000909", "IL_003B", "06008768"): ("06008768", "System.Reflection.RuntimeModule::get_MetadataImport", 95),
    ("06008768", "IL_0001", "060084C3"): ("060084C3", "System.Reflection.MetadataImport::.ctor", 95),
    ("060084C3", "IL_0006", "06000C99"): ("06000C99", "System.ArgumentNullException::ThrowIfNull", 95),
    ("06000909", "IL_0044", "0600850A"): ("060008BD", "System.RuntimeType::get_MetadataToken", 95),
    ("06000909", "IL_0049", "060084D4"): ("060084D4", "System.Reflection.MetadataImport::GetNamespace", 95),
    ("060084D4", "IL_000E", "060084F8"): ("060084F8", "System.Reflection.MetadataImport::ThrowBadImageExceptionForHR", 95),
    ("060084D4", "IL_0014", "06000957"): ("06000957", "System.MdUtf8String::.ctor", 95),
    ("06000957", "IL_0009", "060009CC"): ("060009CC", "System.String::strlen", 95),
    ("060009CC", "IL_0001", "06001E9D"): ("06001E9D", "System.SpanHelpers::IndexOfNullByte", 95),
    ("06000909", "IL_0051", "060006EF"): ("0600095B", "System.MdUtf8String::ToString", 95),
    ("0600095B", "IL_0000", "06004A1A"): ("06004A1A", "System.Text.Encoding::get_UTF8", 95),
    ("0600095B", "IL_0011", "0A000056"): ("06001CD6", "System.ReadOnlySpan`1::.ctor", 95),
    ("06000909", "IL_0062", "060005E0"): ("060005E0", "System.GC::KeepAlive", 95),
    ("0600087B", "IL_000D", "060009BC"): ("060009BC", "System.String::IsNullOrEmpty", 135),
    ("060085E5", "IL_004B", "060083DA"): ("060085E6", "System.Reflection.RuntimeAssembly::GetManifestResourceStream", 120),
    ("060085E6", "IL_0004", "060083BD"): ("060083BD", "System.Runtime.CompilerServices.QCallAssembly::.ctor", 215),
    ("060083BD", "IL_001A", "060085CF"): ("060085CF", "System.Reflection.RuntimeAssembly::GetUnderlyingNativeHandle", 215),
    ("060085E6", "IL_000C", "060085E4"): ("060085E4", "System.Reflection.RuntimeAssembly::GetResource", 215),
    ("060085E4", "IL_0009", "06007F9E"): ("06007F9E", "System.Runtime.InteropServices.Marshalling.Utf16StringMarshaller::GetPinnableReference", 215),
    ("06007F9E", "IL_0004", "060009BE"): ("060009BE", "System.String::GetPinnableReference", 210),
    ("060085E6", "IL_001E", "06008628"): ("06008628", "System.Reflection.RuntimeAssembly+ManifestResourceStream::.ctor", 160),
    ("06008628", "IL_0007", "06009779"): ("06009779", "System.IO.UnmanagedMemoryStream::.ctor", 160),
    ("06009779", "IL_0001", "06009144"): ("06009144", "System.IO.Stream::.ctor", 160),
    ("06009144", "IL_0001", "06001920"): ("06001920", "System.MarshalByRefObject::.ctor", 160),
    ("06001920", "IL_0001", "060006ED"): ("060006ED", "System.Object::.ctor", 160),
    ("06009779", "IL_000C", "0600977A"): ("0600977A", "System.IO.UnmanagedMemoryStream::Initialize", 160),
    ("0600977A", "IL_0006", "06000C9B"): ("06000C9B", "System.ArgumentNullException::ThrowIfNull", 160),
    ("0600977A", "IL_0011", "2B0002A6"): ("06000CB1", "System.ArgumentOutOfRangeException::ThrowIfNegative", 160),
    ("06000CB1", "IL_0001", "0A00024B"): ("0600174D", "System.Int64::IsNegative", 320),
    ("0600977A", "IL_001C", "2B0002A6"): ("06000CB1", "System.ArgumentOutOfRangeException::ThrowIfNegative", 160),
}
for il in ("0002", "0009", "0011", "0047", "005E"):
    EDGES["060009F3", "IL_" + il, "0A000011"] = ("06001CDA", "System.ReadOnlySpan`1::get_Length", 90)
for il in ("003E", "0055", "006C"):
    EDGES["060009F3", "IL_" + il, "0A000203"] = ("06001CE5", "System.ReadOnlySpan`1::CopyTo", 90)
for il in ("004C", "0063"):
    EDGES["060009F3", "IL_" + il, "0A000139"] = ("06001E8B", "System.Span`1::Slice", 90)

# Service calls have physical IL visits, never managed-frame entries.
SERVICES = {
    ("06000966", "IL_000E", "06000965"): 90,    # FastAllocateString
    ("060085E4", "IL_0015", "06008621"): 215,   # RuntimeAssembly_GetResource QCall
    ("060084C3", "IL_000D", "060084C2"): 95,    # GetMetadataImport
    ("060084D4", "IL_0009", "060084D3"): 95,    # MetadataImport.GetNamespace
    ("06001E9D", "IL_000A", "06004F37"): 95,    # Vector128 feature test
    ("0600095B", "IL_0016", "06004A0C"): 95,    # existing UTF-8 decoding service
}


def digest(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def audit_rows(file, source, target):
    stack = []
    sites = Counter()
    roots = Counter()
    enters = Counter()
    faults = Counter()
    calls = Counter()
    for row in file.read_text(encoding="utf-8").splitlines():
        fields = row.split("\t")
        if len(fields) != 9:
            raise ValueError(f"invalid event row {row}")
        case, origin, caller, offset, operand, image, callee, name, event = fields
        key = (caller, offset, operand)
        direct = origin == source and callee in ROOTS
        if not direct and key not in EDGES:
            if callee in ROOTS or (stack and origin == target and caller == stack[-1][6]):
                raise ValueError(f"unverified managed dependency {row}")
            continue
        if image != target:
            raise ValueError(f"wrong resource image {row}")
        if direct:
            if not operand.startswith("0A") or name != ROOTS[callee]:
                raise ValueError(f"wrong resource virtual slot {row}")
            if event == "enter":
                sites[case, callee] += 1
                roots[case, caller, offset, operand] += 1
        elif (origin != target or (callee, name) != EDGES[key][:2] or
              not stack or (event == "enter" and stack[-1][6] != caller)):
            raise ValueError(f"wrong resource dependency {row}")
        if event == "enter":
            stack.append(fields[:-1])
            enters[callee] += 1
            if not direct:
                calls[key] += 1
        elif event not in ("return", "unwind") or not stack or stack.pop() != fields[:-1]:
            raise ValueError(f"unbalanced resource event {row}")
        elif event == "unwind":
            faults[callee] += 1
    expected = {("ManifestDispatch::" + key, slot): count * len(INPUTS)
                for slot, methods in SITES.items() for key, count in methods.items()}
    counts = {key: item[2] for key, item in EDGES.items()}
    errors = {ENTRY: 15, SINGLE: 20, "060085E4": 20, "06000C99": 5, "06000C9D": 5}
    if stack or sites != expected or calls != counts or faults != errors:
        raise ValueError(f"manifest events differ {sites} {enters} {faults}")
    print("Manifest dispatch", dict(enters), "unwinds", dict(faults), flush=True)
    return roots


def audit_services(file, roots):
    visits = Counter()
    origins = Counter()
    methods = {key[0] for key in EDGES} | {item[0] for item in EDGES.values()}
    for row in file.read_text(encoding="utf-8").splitlines():
        caller, offset, op, operand, case, token = row.split("\t")
        key = (token, offset, operand)
        if key in EDGES or key in SERVICES:
            if int(op, 16) not in (0x28, 0x6f, 0x73):
                raise ValueError(f"wrong physical IL opcode {row}")
            visits[key] += 1
        if token in methods and 0x10000 <= int(op, 16) < 0x20000:
            raise ValueError(f"unexpected native resource dependency {row}")
        outer = (case, token, offset, operand)
        if outer in roots and int(op, 16) == 0x6f:
            origins[outer] += 1
    expected = {key: item[2] for key, item in EDGES.items()}
    expected.update(SERVICES)
    if visits != expected or origins != roots:
        raise ValueError(f"unexpected resource dependencies {origins} {visits}")
    print("Manifest native dispatches 0", "physical service sites", len(SERVICES), flush=True)


def verify_images(folder, host, audit, rows):
    core = core_library(folder)
    runtime = core.with_name("System.Runtime.dll")
    pins = {name: sha for sha, name in (row.split("  ") for row in PINS.read_text(encoding="ascii").splitlines())}
    if digest(runtime) != pins[runtime.name]:
        raise ValueError("need the pinned .NET 10.0.14 System.Runtime facade")
    print(runtime, digest(runtime), flush=True)
    table = folder / "dispatch.tsv"
    table.write_text("".join(rows[key] + "\n" for key in CASES), encoding="utf-8", newline="\n")
    traces = [folder / "audit.raw.tsv", folder / "audit.managed.tsv"] if audit else []
    output = run(folder, host, "--load", runtime, "--load", core, DLL, table, *traces)
    expected = [f"PASS ManifestDispatch::{key} {len(INPUTS)}" for key in CASES]
    expected.append(f"NovaCLR priority methods={len(CASES)} rows={len(CASES) * len(INPUTS)} exceptions=0")
    if output != expected:
        raise ValueError(f"manifest comparison failed {output}")
    print(*output, sep="\n", flush=True)
    if audit:
        roots = audit_rows(traces[1], digest(folder / DLL), digest(core))
        audit_services(traces[0], roots)
    for label, images in [("core_only", [core]), ("facade_only", [runtime]), ("neither", [])]:
        reject(folder, host, images, label, rows["Local"], 5, "unbound external method", DLL)
    for label, images in [("duplicate_core", [runtime, core, core]), ("duplicate_facade", [runtime, runtime, core])]:
        reject(folder, host, images, label, rows["Local"], 5, "assembly: ambiguous identity", DLL)
    check(folder, host, [core, runtime], "reverse", rows, ("Local",), DLL)


def verify_scopes(work, host, audit):
    # Separate references project a class and a struct via distinct handle
    # families. Both must use the defining metadata image for Type.Namespace.
    provider, caller = work / "provider", work / "scopes"
    provider.mkdir()
    caller.mkdir()
    (provider / "Input.csproj").write_text(PROJECT.format(name="Foreign", output="Library", resource=""),
                                           encoding="utf-8")
    (provider / "Source.cs").write_text(
        "namespace Warehouse.Other { public class Carrier { } public struct Unit { public int Id; } }",
        encoding="utf-8")
    items = ('<ProjectReference Include="../provider/Input.csproj" />\n'
             '    <EmbeddedResource Include="payload.bin" LogicalName="Warehouse.Other.Payload" />')
    project = PROJECT.format(name="ManifestScopes", output="Exe", resource=items)
    (caller / "Input.csproj").write_text(project, encoding="utf-8")
    (caller / "payload.bin").write_bytes(bytes([67]))
    shutil.copyfile(Path(__file__).with_name("ManifestScopes.cs"), caller / "Source.cs")
    run(caller, "dotnet", "build", "-c", "Release", "-m:1", "--nologo", "-p:NuGetAudit=false")
    folder = caller / "bin/Release/net10.0"
    dll = "ManifestScopes.dll"
    cases = {"Imported": 67, "Registered": 67, "Framework": 16}
    rows = oracle(folder, dll, cases)
    if not host:
        return
    core = core_library(folder)
    table = folder / "scopes.tsv"
    table.write_text("".join(rows[key] + "\n" for key in cases), encoding="utf-8", newline="\n")
    traces = [folder / "scopes.raw.tsv", folder / "scopes.managed.tsv"] if audit else []
    results = run(folder, host, "--load", core.with_name("System.Runtime.dll"), "--load", core,
                  "--load", "Foreign.dll", dll, table, *traces)
    expected = [f"PASS ManifestScopes::{key} {len(INPUTS)}" for key in cases]
    expected.append(f"NovaCLR priority methods={len(cases)} rows={len(cases) * len(INPUTS)} exceptions=0")
    if results != expected:
        raise ValueError(f"registered namespace comparison failed {results}")
    print(*results, sep="\n", flush=True)
    if audit:
        hits = Counter()
        source, target = digest(folder / dll), digest(core)
        for line in traces[1].read_text(encoding="utf-8").splitlines():
            case, origin, _, _, _, image, callee, _, event = line.split("\t")
            if origin == source and image == target and event == "enter":
                hits[case.split("::")[-1], callee] += 1
        roots = {(case, NAMESPACE): len(INPUTS) for case in cases}
        roots.update({(case, ENTRY): len(INPUTS) for case in ("Imported", "Registered")})
        if hits != roots:
            raise ValueError(f"incorrect registered resource dispatch {hits}")


def verify(work, host, audit):
    folder = build(work, Path(DLL).stem)
    print(DLL, "SHA256", digest(folder / DLL), flush=True)
    rows = oracle(folder, DLL, CASES)
    if host:
        verify_images(folder, host, audit, rows)
    verify_scopes(work, host, audit)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--audit", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    native = args.native or args.audit
    if native:
        native = native.resolve(strict=True)
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), native, args.audit is not None)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-manifest-dispatch-") as folder:
            verify(Path(folder).resolve(), native, args.audit is not None)
