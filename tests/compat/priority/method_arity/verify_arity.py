"""Compare generic-arity Type.GetMethod filtering and overload selection to .NET 10.0.14.

With the x64 10.0.403 SDK installed, run
    python -B verify_arity.py --output <fresh path> --native <priority_plain> --audit <bcl_audit_host>
The script exits nonzero on any compilation, reference, execution, refusal or trace mismatch.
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
    "Select": (8, 0, 0), "Order": (8, 1, 0), "Scope": (8, 4, 0), "Numeric": (8, 1, 0),
    "Empty": (6, 1, 0), "Guards": (4, 0, 3), "Retry": (4, 0, 2), "Collision": (7, 2, 3),
    "Variable": (6, 0, 0), "Ownership": (4, 0, 0), "Unspecified": (5, 0, 2), "Modifiers": (7, 1, 1),
}
REFUSALS = {
    "NonNullBinder": "unbound external method",
    "NonNullModifiers": "unsupported framework type or assembly identity",
    "OpenOwner": "unsupported private member hierarchy",
    "UnplannedOwner": "unplanned type search owner",
    "DirectCallSite": "invalid generic type query opcode",
    "UnsupportedOverload": "unbound external method",
}
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
CORELIB = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"

# The audit uses the token as well as the name. GetCorElementType,
# GetGenericParameterCount, HasMethodInstantiation and ConstructInstantiation
# have separate managed wrappers and InternalCall/QCall services in CoreLib.
SERVICES = {
    "06000360": "System.Buffer::BulkMoveWithWriteBarrierInternal",
    "06000748": "System.RuntimeTypeHandle::ConstructName",
    "0600074D": "System.RuntimeTypeHandle::GetDeclaringTypeHandleForGenericVariable",
    "0600074E": "System.RuntimeTypeHandle::GetDeclaringTypeHandle",
    "06000762": "System.RuntimeTypeHandle::IsGenericVariable",
    "06000793": "System.RuntimeMethodHandle::ConstructInstantiation",
    "0600079E": "System.RuntimeMethodHandle::GetUtf8NameInternal",
    "060007A8": "System.RuntimeMethodHandle::HasMethodInstantiation",
    "060007B3": "System.RuntimeMethodHandle::GetGenericParameterCount",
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
    "0600836F": "System.Runtime.CompilerServices.Unsafe::CopyBlockUnaligned",
    "06008379": "System.Runtime.CompilerServices.Unsafe::ReadUnaligned",
    "0600837C": "System.Runtime.CompilerServices.Unsafe::AddByteOffset",
    "06008380": "System.Runtime.CompilerServices.Unsafe::AsRef",
}

PUBLIC_OVERLOADS = {
    "06000AF0": 1, "06000AF1": 1, "06000AF6": 34, "06000AF7": 1,
    "06000AF8": 33, "06000AF9": 1, "06000AFA": 4,
}

MANAGED = {
    "System.RuntimeType::GetMethodImpl", "System.RuntimeType::GetMethodImplCommon",
    "System.RuntimeType::GetMethodCandidates", "System.RuntimeType::FilterHelper",
    "System.RuntimeType::FilterApplyMethodInfo", "System.RuntimeType::FilterApplyMethodBase",
    "System.Reflection.RuntimeMethodInfo::get_GenericParameterCount",
    "System.RuntimeMethodHandle::GetGenericParameterCount",
    "System.RuntimeMethodHandle::ConstructInstantiation",
    "System.DefaultBinder::SelectMethod", "System.DefaultBinder::CanChangePrimitive",
    "System.Reflection.RuntimeParameterInfo::get_ParameterType", "System.Reflection.RuntimeMethodInfo::ToString",
    "System.Signature::get_ReturnType", "System.Reflection.MethodBase::GetParameterTypes",
    "System.String::ToLowerInvariant", "System.String::FastAllocateString",
    "System.Globalization.TextInfo::ToLower", "System.Globalization.GlobalizationMode::get_Invariant",
    "System.Globalization.InvariantModeCasing::ToLower", "System.Globalization.CharUnicodeInfo::ToLower",
    "System.Globalization.CharUnicodeInfo::get_LowercaseValues",
    "System.Globalization.CharUnicodeInfo::GetCategoryCasingTableOffsetNoBoundsChecks",
    "System.MemoryExtensions::AsSpan",
    "System.ReadOnlySpan`1::CopyTo", "System.Span`1::Slice", "System.Buffer::Memmove",
    "System.Reflection.SignatureTypeExtensions::MatchesParameterTypeExactly",
    "System.ArgumentNullException::.ctor", "System.ArgumentOutOfRangeException::ThrowIfNegative",
    "System.ArgumentOutOfRangeException::.ctor", "System.Int32::IsNegative",
    "System.Int32::TryFormat", "System.Number::TryNegativeInt32ToDecStr",
    "System.RuntimeTypeHandle::GetDeclaringType",
}

PER_AMBIGUITY = {
    "System.ThrowHelper::GetAmbiguousMatchException", "System.SR::get_Arg_AmbiguousMatchException_MemberInfo",
    "System.Reflection.MethodBase::AppendParameters",
    "System.Buffers.SharedArrayPool`1::Rent", "System.Buffers.SharedArrayPool`1::Return",
    "System.Reflection.AmbiguousMatchException::.ctor",
}

PER_RANGE = {
    "System.ArgumentOutOfRangeException::ThrowNegative", "System.ArgumentOutOfRangeException::.ctor",
    "System.SR::get_ArgumentOutOfRange_Generic_MustBeNonNegative",
    "System.Int32::TryFormat", "System.Number::TryNegativeInt32ToDecStr",
}


def execute(output, label, *args, tier=0, invariant=0, allow_nonzero=False):
    result = subprocess.run(args, cwd=output, env=dict(os.environ, DOTNET_TieredCompilation=str(tier),
                                                    DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=str(invariant)),
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False, timeout=180)
    (output / f"{label}.log").write_bytes(result.stdout)
    lines = result.stdout.decode("utf-8", errors="replace").splitlines()
    if result.returncode and not allow_nonzero:
        raise RuntimeError(f"{label} failed with {result.returncode}\n" + "\n".join(lines))
    return result.returncode, lines


def prepare(output, dotnet, cases_dir):
    pack = dotnet / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    csc = dotnet / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = ("System.Runtime", "System.Runtime.Loader", "System.Console", "System.IO", "System.Collections")

    def build(folder, name, *options, exe=False):
        path = output / folder / (name + ".dll")
        path.parent.mkdir(exist_ok=True)
        execute(output, f"compile-{folder}", dotnet / "dotnet.exe", csc, "-nologo", "-langversion:14",
                "-nullable:enable", "-codepage:65001", "-deterministic", "-optimize+", "-warnaserror+",
                "-target:exe" if exe else "-target:library",
                *(f"-r:{pack / (ref + '.dll')}" for ref in refs), f"-out:{path}", cases_dir / (name + ".cs"), *options)
        return path

    body = build("body", "Choices")
    entry = build("entry", "Arity", f"-resource:{body},Choices.dll", exe=True)
    build("refusals", "Refusals", f"-resource:{body},Choices.dll")
    if set(entry.parent.glob("*.dll")) != {entry}:
        raise ValueError("unexpected adjacent images")
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    entry.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    expected = None
    for tier, invariant in ((0, 0), (1, 0), (0, 1)):
        _, rows = execute(output, f"reference-{tier}-{invariant}", dotnet / "dotnet.exe",
                          "--fx-version", FX, entry, tier=tier, invariant=invariant)
        if rows[0] != FX or len(rows) != 1 + len(CASES) or (expected and expected != rows):
            raise ValueError(f"unexpected .NET {FX} behavior for tier {tier}\n" + "\n".join(rows))
        expected = rows
        for name, row in zip(CASES, rows[1:]):
            owner, test, *values = row.split("\t")
            masks = [int(v) ^ x for v, x in zip(values, INPUTS)]
            if owner != "Arity" or test != name or len(values) != len(INPUTS) or set(masks) != {15}:
                raise ValueError(row)
        print(f".NET {FX} tier={tier} invariant={invariant} passed {len(CASES)*len(INPUTS)} rows", flush=True)
    (output / "cases.tsv").write_text("\n".join(rows[1:]) + "\n", encoding="utf-8", newline="\n")
    refusal_rows = [
        "\t".join(("Refusals", name, *(str(x ^ 1) for x in INPUTS))) for name in REFUSALS
    ]
    refusal_rows.append("\t".join(("Refusals", "Recovery", *(str(x ^ 15) for x in INPUTS))))
    (output / "refusals.tsv").write_text("\n".join(refusal_rows) + "\n", encoding="utf-8", newline="\n")


def replay(output, dotnet, native, label):
    fx = dotnet / "shared/Microsoft.NETCore.App" / FX
    core = (fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll")
    body = output / "body/Choices.dll"
    for mode, paths in (("framework", core), ("adjacent", (body, *reversed(core)))):
        methods = CASES
        expected = [f"PASS Arity::{name} {len(INPUTS)}" for name in methods]
        expected.append(f"NovaCLR priority methods={len(methods)} rows={len(methods)*len(INPUTS)} exceptions=0")
        options = [item for path in paths for item in ("--load", path)]
        _, lines = execute(output, f"{label}-{mode}", native, *options, output / "entry/Arity.dll",
                           output / "cases.tsv")
        if lines != expected:
            raise ValueError(f"unexpected {mode} output\n" + "\n".join(lines))
        print(mode, lines[-1], flush=True)

    # Verify explicit refusals return status=5 with expected diagnostics, and the
    # host immediately recovers to pass a subsequent valid lookup in the same run.
    options = [item for path in core for item in ("--load", path)]
    rc, lines = execute(output, f"{label}-refusals", native, *options, output / "refusals/Refusals.dll",
                        output / "refusals.tsv", allow_nonzero=True)
    if rc != 1:
        raise ValueError(f"expected refusal exit 1, got {rc}\n" + "\n".join(lines))
    summary = lines[-2:]
    expected_tail = [f"PASS Refusals::Recovery {len(INPUTS)}",
                     f"NovaCLR priority methods={len(REFUSALS) + 1} rows={(len(REFUSALS) + 1)*len(INPUTS)} exceptions=0"]
    if summary != expected_tail:
        raise ValueError(f"recovery after refusal failed\n" + "\n".join(lines))
    for name, reason in REFUSALS.items():
        hits = [line for line in lines if f"Refusals::{name} " in line and "status=5" in line]
        details = [line for line in lines if f"[Refusals.dll!Refusals.{name}]" in line and reason in line]
        if len(hits) != len(INPUTS) or len(details) != len(INPUTS):
            raise ValueError(f"unexpected refusal for {name}: {hits} / {details}")
    print(f"refusals={len(REFUSALS)*len(INPUTS)} status=5 recovery=PASS({len(INPUTS)})", flush=True)


def check_trace(lines, source):
    stack = []
    entries, returns, throws, services, public, overloads = (Counter() for _ in range(6))
    folded, edges, throw_sites = Counter(), Counter(), Counter()
    expected = [{f"Arity::{case}": counts[column] * len(INPUTS) for case, counts in CASES.items() if counts[column]}
                for column in range(3)]
    for line in lines:
        row = line.rstrip("\n").split("\t")
        case, caller_image, caller, site, operand, image, target, method, event = row
        if not stack:
            if caller_image != source or method != "System.Type::GetMethod":
                continue
            if event != "enter" or not operand.startswith("0A") or target not in PUBLIC_OVERLOADS:
                raise ValueError(f"invalid entry {row}")
            public[case] += 1
            overloads[target] += 1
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

    expected_overloads = {tok: count * len(INPUTS) for tok, count in PUBLIC_OVERLOADS.items()}
    if stack or MANAGED - returns.keys() or [public, folded, throws] != expected or overloads != expected_overloads:
        raise ValueError((len(stack), MANAGED - returns.keys(), public, folded, throws, overloads))

    ambiguities = (CASES["Collision"][2] + CASES["Unspecified"][2]) * len(INPUTS)
    ranges = (2 + 1) * len(INPUTS)
    nulls = (1 + CASES["Retry"][2]) * len(INPUTS)
    if throw_sites != {
        ("System.DefaultBinder::SelectMethod", "IL_01E2"): ambiguities,
        ("System.ArgumentNullException::Throw", "IL_0006"): nulls,
        ("System.ArgumentOutOfRangeException::ThrowNegative", "IL_001D"): ranges,
    }:
        raise ValueError(throw_sites)

    counts = {
        "System.SystemException::.ctor": nulls + ambiguities + ranges,
        "System.ArgumentNullException::.ctor": nulls,
        "System.ArgumentException::.ctor": nulls + ranges,
        "System.SR::Format": ambiguities + ranges,
        "System.String::Format": ambiguities + ranges,
        "System.String::FormatHelper": ambiguities + ranges,
        "System.Text.ValueStringBuilder::AppendFormatHelper": ambiguities + ranges,
        **{name: ambiguities for name in PER_AMBIGUITY},
        **{name: ranges for name in PER_RANGE},
    }
    for name, count in counts.items():
        if entries[name] != count:
            raise ValueError((name, count, entries[name]))
        expected_returns = 0 if name == "System.ArgumentOutOfRangeException::ThrowNegative" else count
        if returns[name] != expected_returns:
            raise ValueError((name, expected_returns, returns[name]))

    # Verify exact physical CoreLib IL edges across all seven overloads, generic
    # arity filtering, negative range guards, exact matching and MVAR display.
    lower = sum(folded.values())
    paths = {
        ("06000AF0", "IL_0006", "06000AF3", "06000AF3"): 1 * len(INPUTS),
        ("06000AF1", "IL_0004", "06000AF2", "06000AF2"): 1 * len(INPUTS),
        ("06000AF6", "IL_0005", "06000AF7", "06000AF7"): 34 * len(INPUTS),
        ("06000AF7", "IL_0009", "06000AF9", "06000AF9"): 35 * len(INPUTS),
        ("06000AF8", "IL_0008", "06000AF9", "06000AF9"): 33 * len(INPUTS),
        ("06000AF9", "IL_000B", "06000AFA", "06000AFA"): 69 * len(INPUTS),
        ("06000AFA", "IL_0011", "2B000032", "06000CB1"): 72 * len(INPUTS),
        ("06000CB1", "IL_0001", "0A00024B", "060016BB"): 72 * len(INPUTS),
        ("06000CB1", "IL_0010", "2B000214", "06000CA8"): ranges,
        ("06004BFD", "IL_023D", "060018D5", "06001662"): ranges,
        ("06001AF2", "IL_001E", "2B000440", "06001B00"): ranges,
        ("06000AFA", "IL_004B", "06000AFB", "06000864"): 67 * len(INPUTS),
        ("06000AF4", "IL_003E", "06000AF5", "06000863"): 2 * len(INPUTS),
        ("06000854", "IL_003A", "060088DD", "06008729"): 284 * len(INPUTS),
        ("06008729", "IL_0001", "060007B4", "060007B4"): 284 * len(INPUTS),
        ("0600872A", "IL_0045", "06000794", "06000794"): 3 * len(INPUTS),
        ("06000844", "IL_0013", "06000A49", "06000A49"): lower,
        ("0600084B", "IL_0122", "06008A8A", "06008A8A"): 55 * len(INPUTS),
        ("060011E9", "IL_00B2", "06008A8A", "06008A8A"): 70 * len(INPUTS),
        ("06008A8A", "IL_0019", "06008965", "0600878B"): 125 * len(INPUTS),
        ("0600090C", "IL_0014", "0600074F", "0600074F"): 5 * len(INPUTS),
    }
    for edge, count in paths.items():
        if edges[edge] != count:
            raise ValueError((edge, count, edges[edge]))
    if services["System.RuntimeTypeHandle::GetDeclaringTypeHandleForGenericVariable"] != len(INPUTS):
        raise ValueError(services["System.RuntimeTypeHandle::GetDeclaringTypeHandleForGenericVariable"])
    return {
        "entries": entries, "returns": returns, "exceptions": throws, "services": services,
        "throw_sites": {f"{name}@{site}": hits for (name, site), hits in throw_sites.items()},
        "edges": {" ".join(edge): edges[edge] for edge in paths},
        "public": public, "overloads": overloads, "folded": folded,
    }


def self_test_auditor(lines, source):
    # Negative auditor check: substituting managed arity/guard IL with a service
    # or altering a physical IL call site must fail verification.
    mutations = [
        ("service-arity", lambda row: row.replace(
            "\t06008729\tSystem.Reflection.RuntimeMethodInfo::get_GenericParameterCount\tenter",
            "\t06008729\tSystem.Reflection.RuntimeMethodInfo::get_GenericParameterCount\tservice")),
        ("service-guard", lambda row: row.replace(
            "\t06000CB1\tSystem.ArgumentOutOfRangeException::ThrowIfNegative\tenter",
            "\t06000CB1\tSystem.ArgumentOutOfRangeException::ThrowIfNegative\tservice")),
        ("shifted-offset", lambda row: row.replace(
            "\t06000854\tIL_003A\t060088DD\t", "\t06000854\tIL_003B\t060088DD\t")),
    ]
    for name, mutate in mutations:
        altered = [mutate(line) for line in lines]
        if altered == lines:
            raise RuntimeError(f"negative audit mutation {name} had no effect")
        try:
            check_trace(altered, source)
        except ValueError:
            continue
        raise RuntimeError(f"auditor accepted mutated trace: {name}")


def audit(output, dotnet, host, label):
    fx = dotnet / "shared/Microsoft.NETCore.App" / FX
    core = fx / "System.Private.CoreLib.dll"
    if sha256(core.read_bytes()).hexdigest() != CORELIB:
        raise ValueError("audit requires x64 CoreLib 10.0.14")
    entry = output / "entry/Arity.dll"
    source = sha256(entry.read_bytes()).hexdigest()
    managed = output / f"{label}-managed.tsv"
    _, lines = execute(output, f"{label}-audit", host, "--load", fx / "System.Runtime.dll",
                       "--load", core, entry, output / "cases.tsv", output / f"{label}-raw.tsv", managed)
    expected = [f"PASS Arity::{name} {len(INPUTS)}" for name in CASES]
    expected.append(f"NovaCLR priority methods={len(CASES)} rows={len(CASES)*len(INPUTS)} exceptions=0")
    if lines != expected:
        raise ValueError(f"unexpected audit output {lines}")
    trace_lines = managed.read_text(encoding="utf-8").splitlines()
    summary = check_trace(trace_lines, source)
    self_test_auditor(trace_lines, source)
    (output / f"{label}-audit.json").write_text(json.dumps(summary, indent=2, sort_keys=True) + "\n",
                                                encoding="utf-8")
    print(f"managed IL audit lookups={sum(summary['public'].values())} overloads={len(summary['overloads'])} "
          f"folded={sum(summary['folded'].values())} throws={sum(summary['exceptions'].values())} "
          f"methods={len(summary['entries'])} negative_audit=3/3", flush=True)


def verify(work, args):
    work.mkdir(exist_ok=True, parents=True)
    root = args.dotnet.resolve(strict=True)
    cases_dir = args.cases.resolve(strict=True)
    if not args.reuse:
        prepare(work, root, cases_dir)
    if args.native:
        replay(work, root, args.native.resolve(strict=True), args.label)
    if args.audit:
        audit(work, root, args.audit.resolve(strict=True), args.label)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, help="keep the assemblies, reference and audit logs here")
    parser.add_argument("--dotnet", default=Path("C:/Program Files/dotnet"), type=Path)
    parser.add_argument("--cases", default=HERE, type=Path)
    parser.add_argument("--native", type=Path, help="priority_plain executable for two loading orders and refusals")
    parser.add_argument("--audit", type=Path, help="bcl_audit_host executable for the managed call trace")
    parser.add_argument("--label", default="native")
    parser.add_argument("--reuse", action="store_true")
    args = parser.parse_args()
    if args.output:
        verify(args.output.resolve(), args)
    elif args.reuse:
        parser.error("--reuse requires --output")
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-arity-") as output:
            verify(Path(output), args)
