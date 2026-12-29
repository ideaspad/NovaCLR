"""Compare case-sensitive, IgnoreCase and ExactBinding Type.GetMethod searches to .NET 10.0.14.

With the x64 10.0.403 SDK installed, run
    python -B verify_matching.py --output <fresh path> --native <priority_plain> --audit <bcl_audit_host>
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
# Indexed by test, each row counts public lookups, case-folded lookups and caught exceptions.
CASES = {
    "Order": (7, 4, 0), "Scope": (8, 8, 0), "Collision": (6, 4, 2), "Conversion": (8, 8, 0),
    "Reference": (4, 4, 1), "Retry": (4, 1, 3), "Unicode": (8, 7, 0), "Empty": (5, 2, 1),
    "Identity": (8, 8, 0),
}
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
CORELIB = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"

# The audit uses the token as well as the name. GetCorElementType has
# separate managed and QCall overloads in this x64 implementation image.
SERVICES = {
    "06000360": "System.Buffer::BulkMoveWithWriteBarrierInternal",
    "06000748": "System.RuntimeTypeHandle::ConstructName",
    "0600074E": "System.RuntimeTypeHandle::GetDeclaringTypeHandle",
    "06000762": "System.RuntimeTypeHandle::IsGenericVariable",
    "0600079E": "System.RuntimeMethodHandle::GetUtf8NameInternal",
    "060007A8": "System.RuntimeMethodHandle::HasMethodInstantiation",
    "060007F3": "System.RuntimeFieldHandle::<GetRVAFieldInfo>g____PInvoke|24_0",
    "06000965": "System.String::FastAllocateString",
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
    "06008158": "System.Runtime.CompilerServices.MethodTable::GetNumInstanceFieldBytes",
    "06008177": "System.Runtime.CompilerServices.TypeHandle::CanCastTo_NoCacheLookup",
    "06008178": "System.Runtime.CompilerServices.TypeHandle::GetCorElementType",
    "0600835F": "System.Runtime.CompilerServices.Unsafe::AsPointer",
    "06008361": "System.Runtime.CompilerServices.Unsafe::As",
    "06008362": "System.Runtime.CompilerServices.Unsafe::As",
    "06008363": "System.Runtime.CompilerServices.Unsafe::Add",
    "06008364": "System.Runtime.CompilerServices.Unsafe::Add",
    "06008366": "System.Runtime.CompilerServices.Unsafe::Add",
    "06008367": "System.Runtime.CompilerServices.Unsafe::AddByteOffset",
    "06008369": "System.Runtime.CompilerServices.Unsafe::BitCast",
    "06008379": "System.Runtime.CompilerServices.Unsafe::ReadUnaligned",
    "0600837C": "System.Runtime.CompilerServices.Unsafe::AddByteOffset",
    "06008380": "System.Runtime.CompilerServices.Unsafe::AsRef",
}

MANAGED = {
    "System.RuntimeType::GetMethodCandidates", "System.RuntimeType::FilterHelper",
    "System.RuntimeType::FilterApplyMethodBase", "System.DefaultBinder::SelectMethod",
    "System.DefaultBinder::CanChangePrimitive", "System.DefaultBinder::FindMostSpecificType",
    "System.Reflection.RuntimeParameterInfo::get_ParameterType", "System.Reflection.RuntimeMethodInfo::ToString",
    "System.Signature::get_ReturnType", "System.Reflection.MethodBase::GetParameterTypes",
    "System.String::ToLowerInvariant", "System.String::FastAllocateString",
    "System.Globalization.TextInfo::ToLower", "System.Globalization.GlobalizationMode::get_Invariant",
    "System.Globalization.InvariantModeCasing::ToLower", "System.Globalization.CharUnicodeInfo::ToLower",
    "System.Globalization.CharUnicodeInfo::get_LowercaseValues",
    "System.Globalization.CharUnicodeInfo::GetCategoryCasingTableOffsetNoBoundsChecks",
    "System.Globalization.SurrogateCasing::ToLower", "System.MemoryExtensions::AsSpan",
    "System.ReadOnlySpan`1::CopyTo", "System.Span`1::Slice", "System.Buffer::Memmove",
    "System.Reflection.SignatureTypeExtensions::MatchesParameterTypeExactly",
    "System.ArgumentNullException::.ctor",
}
PER_AMBIGUITY = {
    "System.ThrowHelper::GetAmbiguousMatchException", "System.SR::get_Arg_AmbiguousMatchException_MemberInfo",
    "System.SR::Format", "System.String::Format", "System.String::FormatHelper",
    "System.Text.ValueStringBuilder::AppendFormatHelper", "System.Reflection.MethodBase::AppendParameters",
    "System.Buffers.SharedArrayPool`1::Rent", "System.Buffers.SharedArrayPool`1::Return",
    "System.Reflection.AmbiguousMatchException::.ctor",
}


def execute(output, label, *args, tier=0, invariant=0):
    result = subprocess.run(args, cwd=output, env=dict(os.environ, DOTNET_TieredCompilation=str(tier),
                                                    DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=str(invariant)),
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

    body = build("body", "Signatures")
    entry = build("entry", "Matching", f"-resource:{body},Signatures.dll", exe=True)
    if set(entry.parent.glob("*.dll")) != {entry}:
        raise ValueError("unexpected adjacent images")
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    entry.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    expected = None
    for tier, invariant in ((0, 0), (1, 0), (0, 1)):
        rows = execute(output, f"reference-{tier}-{invariant}", dotnet / "dotnet.exe",
                       "--fx-version", FX, entry, tier=tier, invariant=invariant)
        if rows[0] != FX or len(rows) != 1 + len(CASES) or (expected and expected != rows):
            raise ValueError(f"unexpected .NET {FX} behavior for tier {tier}\n" + "\n".join(rows))
        expected = rows
        for name, row in zip(CASES, rows[1:]):
            owner, test, *values = row.split("\t")
            masks = [int(v) ^ x for v, x in zip(values, INPUTS)]
            if owner != "Matching" or test != name or len(values) != len(INPUTS) or set(masks) != {15}:
                raise ValueError(row)
        print(f".NET {FX} tier={tier} invariant={invariant} passed {len(CASES)*len(INPUTS)} rows", flush=True)
    (output / "cases.tsv").write_text("\n".join(rows[1:]) + "\n", encoding="utf-8", newline="\n")


def replay(output, dotnet, native, label):
    fx = dotnet / "shared/Microsoft.NETCore.App" / FX
    core = (fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll")
    body = output / "body/Signatures.dll"
    for mode, paths in (("framework", core), ("adjacent", (body, *reversed(core)))):
        methods = CASES
        expected = [f"PASS Matching::{name} {len(INPUTS)}" for name in methods]
        expected.append(f"NovaCLR priority methods={len(methods)} rows={len(methods)*len(INPUTS)} exceptions=0")
        options = [item for path in paths for item in ("--load", path)]
        lines = execute(output, f"{label}-{mode}", native, *options, output / "entry/Matching.dll",
                        output / "cases.tsv")
        if lines != expected:
            raise ValueError(f"unexpected {mode} output\n" + "\n".join(lines))
        print(mode, lines[-1], flush=True)


def audit(output, dotnet, host, label):
    fx = dotnet / "shared/Microsoft.NETCore.App" / FX
    core = fx / "System.Private.CoreLib.dll"
    if sha256(core.read_bytes()).hexdigest() != CORELIB:
        raise ValueError("audit requires x64 CoreLib 10.0.14")
    entry = output / "entry/Matching.dll"
    source = sha256(entry.read_bytes()).hexdigest()
    managed = output / f"{label}-managed.tsv"
    lines = execute(output, f"{label}-audit", host, "--load", fx / "System.Runtime.dll",
                    "--load", core, entry, output / "cases.tsv", output / f"{label}-raw.tsv", managed)
    expected = [f"PASS Matching::{name} {len(INPUTS)}" for name in CASES]
    expected.append(f"NovaCLR priority methods={len(CASES)} rows={len(CASES)*len(INPUTS)} exceptions=0")
    if lines != expected:
        raise ValueError(f"unexpected audit output {lines}")

    stack = []
    entries, returns, throws, services, public = (Counter() for _ in range(5))
    folded, edges, throw_sites = Counter(), Counter(), Counter()
    expected = [{f"Matching::{case}": counts[column] * len(INPUTS) for case, counts in CASES.items() if counts[column]}
                for column in range(3)]
    with managed.open(encoding="utf-8") as stream:
        for line in stream:
            row = line.rstrip("\n").split("\t")
            case, caller_image, caller, site, operand, image, target, method, event = row
            if not stack:
                if caller_image != source or method != "System.Type::GetMethod":
                    continue
                if event != "enter" or not operand.startswith("0A") or target != "06000AF0":
                    raise ValueError(f"invalid entry {row}")
                public[case] += 1
            elif caller_image != CORELIB or caller != stack[-1][6] or case != stack[-1][0]:
                if event not in ("return", "unwind"):
                    raise ValueError(f"mismatched caller {row}")
            if image != CORELIB or not site.startswith("IL_"):
                raise ValueError(f"unexpected implementation {row}")
            if event == "enter":
                stack.append(row[:-1])
                entries[method] += 1
                edges[(caller, site, operand, target)] += 1
                if method == "System.String::ToLowerInvariant":
                    folded[case] += 1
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
    if stack or MANAGED - returns.keys() or [public, folded, throws] != expected:
        raise ValueError((len(stack), MANAGED - returns.keys(), public, folded, throws))
    nulls = throws["Matching::Retry"]
    ambiguities = sum(throws.values()) - nulls
    if throw_sites != {("System.DefaultBinder::SelectMethod", "IL_01E2"): ambiguities,
                       ("System.ArgumentNullException::Throw", "IL_0006"): nulls}:
        raise ValueError(throw_sites)
    constructors = {"System.SystemException::.ctor": nulls + ambiguities,
                    "System.ArgumentNullException::.ctor": nulls, "System.ArgumentException::.ctor": nulls}
    counts = {**constructors, **{name: ambiguities for name in PER_AMBIGUITY}}
    for name, count in counts.items():
        if entries[name] != count or returns[name] != entries[name]:
            raise ValueError((name, entries[name], returns[name]))

    # Distinguish FilterApplyMethodBase's ExactBinding branch from the
    # subsequent signature checks inside DefaultBinder.SelectMethod.
    lower = sum(folded.values())
    paths = {
        ("06000844", "IL_0013", "06000A49", "06000A49"): lower,
        ("06000A49", "IL_0006", "060038A7", "060038A7"): lower,
        ("060038A7", "IL_0013", "060036E3", "060036E3"): lower,
        ("06000938", "IL_002B", "0A0001B3", "060087DB"): lower,
        ("06000938", "IL_0011", "0A0001B3", "060087DB"): sum(public.values()) - lower - nulls,
        ("0600084B", "IL_0122", "06008A8A", "06008A8A"): 66 * len(INPUTS),
        ("060011E9", "IL_00B2", "06008A8A", "06008A8A"): 58 * len(INPUTS),
        ("06008A8A", "IL_0019", "06008965", "0600878B"): 124 * len(INPUTS),
    }
    for edge, count in paths.items():
        if edges[edge] != count:
            raise ValueError((edge, count, edges[edge]))
    summary = {"entries": entries, "returns": returns, "exceptions": throws, "services": services,
               "throw_sites": {f"{name}@{site}": hits for (name, site), hits in throw_sites.items()},
               "edges": {" ".join(edge): edges[edge] for edge in paths}, "public": public, "folded": folded}
    (output / f"{label}-audit.json").write_text(json.dumps(summary, indent=2, sort_keys=True) + "\n",
                                                encoding="utf-8")
    print(f"managed IL audit lookups={sum(public.values())} folded={lower} "
          f"ambiguities={ambiguities} nulls={nulls} methods={len(entries)}", flush=True)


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
        with tempfile.TemporaryDirectory(prefix="novaclr-matching-") as output:
            verify(Path(output), args)
