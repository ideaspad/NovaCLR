"""Compare private method and constructor ambiguities to .NET 10.0.14.

With the x64 10.0.403 SDK installed, run
    python -B verify_collision.py --output <fresh path> --native <priority_plain> --audit <bcl_audit_host>
The script exits nonzero on any compilation, reference, execution or trace mismatch.
"""
import argparse
from collections import Counter
from hashlib import sha256
import json
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FX = "10.0.14"
SDK = "10.0.403"
CASES = ("Method", "Constructor", "Specificity", "Identity", "Arrays", "Interfaces")
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
CORELIB = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"

# The audit uses the token as well as the name. GetCorElementType has
# separate managed and QCall overloads in this x64 implementation image.
SERVICES = {
    "06000360": "System.Buffer::BulkMoveWithWriteBarrierInternal",
    "06000728": "System.RuntimeTypeHandle::GetElementTypeHandle",
    "06000748": "System.RuntimeTypeHandle::ConstructName",
    "0600074E": "System.RuntimeTypeHandle::GetDeclaringTypeHandle",
    "06000762": "System.RuntimeTypeHandle::IsGenericVariable",
    "0600079E": "System.RuntimeMethodHandle::GetUtf8NameInternal",
    "060007A8": "System.RuntimeMethodHandle::HasMethodInstantiation",
    "060009AE": "System.String::.ctor",
    "06001321": "System.Func`2::.ctor",
    "06001EAB": "System.SpanHelpers::Memmove",
    "06001F56": "System.SR::GetResourceString",
    "06003E00": "System.Threading.Interlocked::CompareExchangeObject",
    "06003E0E": "System.Threading.Interlocked::Exchange",
    "06003E2F": "System.Threading.Monitor::TryEnter_FastPath",
    "06003E38": "System.Threading.Monitor::Exit_FastPath",
    "06003EAC": "System.Threading.Thread::FastPollGC",
    "06004A0C": "System.Text.Encoding::GetString",
    "06004D1B": "System.Runtime.DependentHandle::InternalAlloc",
    "06004F37": "System.Runtime.Intrinsics.Vector128::get_IsHardwareAccelerated",
    "06006C15": "System.Runtime.Intrinsics.X86.X86Base::get_IsSupported",
    "06007833": "System.Runtime.Intrinsics.X86.Lzcnt::get_IsSupported",
    "060078A1": "System.Runtime.Intrinsics.X86.Sse2::get_IsSupported",
    "06007AA3": "System.Runtime.InteropServices.GCHandle::_InternalAlloc",
    "06007BA9": "System.Runtime.InteropServices.MemoryMarshal::GetArrayDataReference",
    "06008106": "System.Runtime.CompilerServices.RuntimeHelpers::TryGetHashCode",
    "06008107": "System.Runtime.CompilerServices.RuntimeHelpers::GetHashCodeSlow",
    "0600810F": "System.Runtime.CompilerServices.RuntimeHelpers::AllocateUninitializedClone",
    "06008110": "System.Runtime.CompilerServices.RuntimeHelpers::IsBitwiseEquatable",
    "0600811B": "System.Runtime.CompilerServices.RuntimeHelpers::GetMethodTable",
    "06008134": "System.Runtime.CompilerServices.RuntimeHelpers::IsReferenceOrContainsReferences",
    "06008177": "System.Runtime.CompilerServices.TypeHandle::CanCastTo_NoCacheLookup",
    "06008178": "System.Runtime.CompilerServices.TypeHandle::GetCorElementType",
    "0600835F": "System.Runtime.CompilerServices.Unsafe::AsPointer",
    "06008361": "System.Runtime.CompilerServices.Unsafe::As",
    "06008362": "System.Runtime.CompilerServices.Unsafe::As",
    "06008363": "System.Runtime.CompilerServices.Unsafe::Add",
    "06008364": "System.Runtime.CompilerServices.Unsafe::Add",
    "06008366": "System.Runtime.CompilerServices.Unsafe::Add",
    "06008369": "System.Runtime.CompilerServices.Unsafe::BitCast",
    "06008379": "System.Runtime.CompilerServices.Unsafe::ReadUnaligned",
    "0600837C": "System.Runtime.CompilerServices.Unsafe::AddByteOffset",
    "06008380": "System.Runtime.CompilerServices.Unsafe::AsRef",
}

MANAGED = {
    "System.RuntimeType::GetMethodCandidates", "System.RuntimeType::GetConstructorCandidates",
    "System.DefaultBinder::FindMostSpecificMethod", "System.DefaultBinder::FindMostSpecificType",
    "System.DefaultBinder::GetHierarchyDepth", "System.RuntimeType::GetParentType",
    "System.Reflection.RuntimeConstructorInfo::get_DeclaringType",
    "System.Reflection.RuntimeParameterInfo::get_ParameterType",
    "System.Reflection.RuntimeMethodInfo::get_DeclaringType", "System.RuntimeType::GetElementType",
    "System.Reflection.RuntimeConstructorInfo::ToString", "System.Reflection.RuntimeMethodInfo::ToString",
    "System.RuntimeType::ToString", "System.RuntimeType+RuntimeTypeCache::GetToString",
    "System.Type::FormatTypeName", "System.MdUtf8String::ToString", "System.Exception::set_HResult",
}
PER_THROW = {
    "System.ThrowHelper::GetAmbiguousMatchException", "System.SR::get_Arg_AmbiguousMatchException_MemberInfo",
    "System.SR::Format", "System.String::Format", "System.String::FormatHelper",
    "System.Text.ValueStringBuilder::AppendFormatHelper", "System.Reflection.MethodBase::AppendParameters",
    "System.Buffers.SharedArrayPool`1::Rent", "System.Buffers.SharedArrayPool`1::Return",
    "System.Reflection.AmbiguousMatchException::.ctor", "System.SystemException::.ctor",
}


def execute(output, label, *args, tier=0):
    result = subprocess.run(args, cwd=output, env=dict(os.environ, DOTNET_TieredCompilation=str(tier)),
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False, timeout=180)
    (output / f"{label}.log").write_bytes(result.stdout)
    lines = result.stdout.decode("utf-8", errors="replace").splitlines()
    if result.returncode:
        raise RuntimeError(f"{label} failed with {result.returncode}\n" + "\n".join(lines))
    return lines


def prepare(output, dotnet):
    pack = dotnet / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    csc = dotnet / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = ("System.Runtime", "System.Runtime.Loader", "System.Console", "System.IO", "System.Collections")

    def build(folder, name, *options, exe=False):
        path = output / folder / (name + ".dll")
        path.parent.mkdir(exist_ok=True)
        execute(output, f"compile-{folder}", dotnet / "dotnet.exe", csc, "-nologo", "-langversion:14",
                "-nullable:enable", "-codepage:65001", "-deterministic", "-optimize+", "-warnaserror+",
                "-target:exe" if exe else "-target:library",
                *(f"-r:{pack / (ref + '.dll')}" for ref in refs), f"-out:{path}", HERE / (name + ".cs"), *options)
        return path

    body = build("body", "Duplicates")
    entry = build("entry", "Collision", f"-resource:{body},Duplicates.dll", exe=True)
    if set(entry.parent.glob("*.dll")) != {entry}:
        raise ValueError("unexpected adjacent images")
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    entry.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    expected = None
    for tier in (0, 1):
        rows = execute(output, f"reference-{tier}", dotnet / "dotnet.exe", "--fx-version", FX, entry, tier=tier)
        if rows[0] != FX or len(rows) != 1 + len(CASES) or (expected and expected != rows):
            raise ValueError(f"unexpected .NET {FX} behavior for tier {tier}\n" + "\n".join(rows))
        expected = rows
        for name, row in zip(CASES, rows[1:]):
            owner, test, *values = row.split("\t")
            masks = [int(v) ^ x for v, x in zip(values, INPUTS)]
            if owner != "Collision" or test != name or len(values) != len(INPUTS) or set(masks) != {15}:
                raise ValueError(row)
        print(f".NET {FX} tier={tier} passed {len(CASES)*len(INPUTS)} rows", flush=True)
    (output / "cases.tsv").write_text("\n".join(rows[1:]) + "\n", encoding="utf-8", newline="\n")


def replay(output, dotnet, native, label):
    fx = dotnet / "shared/Microsoft.NETCore.App" / FX
    core = (fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll")
    body = output / "body/Duplicates.dll"
    for mode, paths in (("framework", core), ("adjacent", (body, *reversed(core)))):
        methods = CASES
        expected = [f"PASS Collision::{name} {len(INPUTS)}" for name in methods]
        expected.append(f"NovaCLR priority methods={len(methods)} rows={len(methods)*len(INPUTS)} exceptions=0")
        options = [item for path in paths for item in ("--load", path)]
        lines = execute(output, f"{label}-{mode}", native, *options, output / "entry/Collision.dll",
                        output / "cases.tsv")
        if lines != expected:
            raise ValueError(f"unexpected {mode} output\n" + "\n".join(lines))
        print(mode, lines[-1], flush=True)


def audit(output, dotnet, host, label):
    fx = dotnet / "shared/Microsoft.NETCore.App" / FX
    core = fx / "System.Private.CoreLib.dll"
    if sha256(core.read_bytes()).hexdigest() != CORELIB:
        raise ValueError("audit requires x64 CoreLib 10.0.14")
    entry = output / "entry/Collision.dll"
    source = sha256(entry.read_bytes()).hexdigest()
    managed = output / f"{label}-managed.tsv"
    lines = execute(output, f"{label}-audit", host, "--load", fx / "System.Runtime.dll",
                    "--load", core, entry, output / "cases.tsv", output / f"{label}-raw.tsv", managed)
    expected = [f"PASS Collision::{name} {len(INPUTS)}" for name in CASES]
    expected.append(f"NovaCLR priority methods={len(CASES)} rows={len(CASES)*len(INPUTS)} exceptions=0")
    if lines != expected:
        raise ValueError(f"unexpected audit output {lines}")

    stack = []
    entries, returns, throws, services, public = (Counter() for _ in range(5))
    observed = set()
    throw_sites = Counter()
    expected_throws = {"Collision::" + name: count * len(INPUTS)
                       for name, count in zip(CASES, (2, 2, 2, 2, 2, 1), strict=True)}
    with managed.open(encoding="utf-8") as stream:
        for line in stream:
            row = line.rstrip("\n").split("\t")
            case, caller_image, caller, site, operand, image, target, method, event = row
            if not stack:
                if caller_image != source or method not in ("System.Type::GetMethod", "System.Type::GetConstructor"):
                    continue
                if event != "enter" or not operand.startswith("0A"):
                    raise ValueError(f"invalid entry {row}")
                observed.add(case)
                public[(method, target)] += 1
            elif caller_image != CORELIB or caller != stack[-1][6] or case != stack[-1][0]:
                if event not in ("return", "unwind"):
                    raise ValueError(f"mismatched caller {row}")
            if image != CORELIB or not site.startswith("IL_"):
                raise ValueError(f"unexpected implementation {row}")
            if event == "enter":
                stack.append(row[:-1])
                entries[method] += 1
            elif event in ("return", "unwind"):
                if stack.pop() != row[:-1]:
                    raise ValueError(f"unpaired linked event {row}")
                if event == "return":
                    returns[method] += 1
                elif not stack:
                    throws[case] += 1
            elif event == "service":
                if SERVICES.get(target) != method:
                    raise ValueError(f"unexpected native edge {row}")
                services[method] += 1
            elif event == "throw":
                if caller != target or method != stack[-1][-1]:
                    raise ValueError(f"invalid binder throw {row}")
                throw_sites[(method, site)] += 1
            else:
                raise ValueError(f"unknown trace event {row}")
    if (stack or MANAGED - returns.keys() or observed != {"Collision::" + name for name in CASES}
            or len(public) != 4 or throws != expected_throws):
        raise ValueError((len(stack), MANAGED - returns.keys(), observed, public, throws))
    # GetMethodImplCommon with a nonempty Type[] still calls SelectMethod
    # for ExactBinding. Only the exact constructor uses the other throw site.
    if throw_sites != {("System.DefaultBinder::SelectMethod", "IL_01E2"): 10 * len(INPUTS),
                       ("System.DefaultBinder::FindMostDerivedNewSlotMeth", "IL_0020"): len(INPUTS)}:
        raise ValueError(throw_sites)
    if sum(public.values()) != 28 * len(INPUTS):
        raise ValueError(public)
    for name in PER_THROW:
        if entries[name] != sum(throws.values()) or returns[name] != entries[name]:
            raise ValueError((name, entries[name], returns[name]))
    summary = {"entries": entries, "returns": returns, "exceptions": throws, "services": services,
               "throw_sites": {f"{name}@{site}": hits for (name, site), hits in throw_sites.items()},
               "public": {f"{name}@{token}": hits for (name, token), hits in public.items()}}
    (output / f"{label}-audit.json").write_text(json.dumps(summary, indent=2, sort_keys=True) + "\n",
                                                encoding="utf-8")
    print(f"managed IL audit lookups={sum(public.values())} exceptions={sum(throws.values())} "
          f"methods={len(entries)} service_calls={sum(services.values())}", flush=True)


def verify(work, args):
    work.mkdir(exist_ok=True, parents=True)
    root = args.dotnet.resolve(strict=True)
    if not args.reuse:
        prepare(work, root)
    if args.native:
        replay(work, root, args.native.resolve(strict=True), args.label)
    if args.audit:
        audit(work, root, args.audit.resolve(strict=True), args.label)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, help="keep the assemblies, reference and audit logs here")
    parser.add_argument("--dotnet", default=Path("C:/Program Files/dotnet"), type=Path)
    parser.add_argument("--native", type=Path, help="priority_plain executable for two loading orders")
    parser.add_argument("--audit", type=Path, help="bcl_audit_host executable for the managed call trace")
    parser.add_argument("--label", default="native")
    parser.add_argument("--reuse", action="store_true")
    args = parser.parse_args()
    if args.output:
        verify(args.output.resolve(), args)
    elif args.reuse:
        parser.error("--reuse requires --output")
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-collision-") as output:
            verify(Path(output), args)
