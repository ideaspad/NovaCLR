"""Differential & audit verification for linked CoreLib OSPlatform and RuntimeInformation.

Run with --hosts DIR --runtime FX --out NEW [--baseline OLD].
"""
import argparse
from collections import Counter
import json
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests/compat/bcl_audit"))
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))

from joint_pe import Image
from linked_events import LinkedEvent, LinkedFrame, parse_events
from migration import require

CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
RUNTIME = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
RTINFO = "f0b683af8a5db0f4cbaa2119f66ba93a01ee0db8ba1079acd01f01d247c111a6"
INPUTS = (0, 1, -1, -2147483648, 2147483647)
NAMES = (
    "PlatformsAndEquality",
    "ConstrainedVirtuals",
    "RuntimeQueries",
    "ExceptionContracts",
    "GcRootingAndCache",
)
EXPECTED_ENTRIES = {
    "06007E29": "System.Runtime.InteropServices.OSPlatform::get_FreeBSD",
    "06007E2A": "System.Runtime.InteropServices.OSPlatform::get_Linux",
    "06007E2B": "System.Runtime.InteropServices.OSPlatform::get_OSX",
    "06007E2C": "System.Runtime.InteropServices.OSPlatform::get_Windows",
    "06007E2F": "System.Runtime.InteropServices.OSPlatform::Create",
    "06007E30": "System.Runtime.InteropServices.OSPlatform::Equals",
    "06007E32": "System.Runtime.InteropServices.OSPlatform::Equals",
    "06007E33": "System.Runtime.InteropServices.OSPlatform::GetHashCode",
    "06007E34": "System.Runtime.InteropServices.OSPlatform::ToString",
    "06007E35": "System.Runtime.InteropServices.OSPlatform::op_Equality",
    "06007E36": "System.Runtime.InteropServices.OSPlatform::op_Inequality",
    "06007E5A": "System.Runtime.InteropServices.RuntimeInformation::IsOSPlatform",
    "06007E5B": "System.Runtime.InteropServices.RuntimeInformation::get_ProcessArchitecture",
    "06007E5C": "System.Runtime.InteropServices.RuntimeInformation::get_OSDescription",
    "06007E5D": "System.Runtime.InteropServices.RuntimeInformation::get_OSArchitecture",
    "06007E60": "System.Runtime.InteropServices.RuntimeInformation::get_FrameworkDescription",
}
VIRTUAL_CALLS = (
    (CORE, "06001B56", "IL_0056", "060006EF", CORE, "06001CE8", "System.ReadOnlySpan`1::ToString"),
    (CORE, "06002AFB", "IL_002A", "060006EF", CORE, "06001E8A", "System.Span`1::ToString"),
    (CORE, "06007E33", "IL_0013", "0600240A", CORE, "06002430", "System.OrdinalIgnoreCaseComparer::GetHashCode"),
    (CORE, "060082BC", "IL_00B8", "060018D5", CORE, "060027E8", "System.UInt32::TryFormat"),
)
ORIGINS = ("System.Runtime.InteropServices.OSPlatform::", "System.Runtime.InteropServices.RuntimeInformation::")


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify_virtual_calls(path: Path):
    # Version.ToString(Int32) renders the OS version inside RuntimeQueries.
    # ParseVersion also exercises Number.ThrowFormatException<T>.
    # Verify the precise callsite, slot, target and constraint before
    # accepting the corresponding event in this pinned CoreLib image.
    core = Image(path, CORE)
    try:
        for source, caller, site, slot, target, token, member in VIRTUAL_CALLS:
            code, _ = core.site(caller, site, slot)
            declaration, body = core.method(slot), core.method(token)
            require(source == target == core.sha and code.startswith("6f") and
                    body.full_name == member and body.ordinary_il() and
                    body.name == declaration.name and body.signature == declaration.signature and
                    body.flags & declaration.flags & 0x40, f"invalid virtual dispatch {caller} {site}")
        version = core.method("06002AFB")
        prefix, _ = core.site("06002AFB", "IL_0024", "060006EF")
        require(version.full_name == "System.Version::ToString" and
                version.signature.hex() == "20010e08" and
                core.method("060006EF").full_name == "System.Object::ToString" and
                prefix == "fe160600001b6fef060006" and
                core.blob(core.row(27, 6)[0]).hex() == "1511871c0103" and
                core.type_name(0x1c7) == "System.Span`1", "wrong Version Span<char> constraint")
        failure = core.method("06001B56")
        prefix, _ = core.site("06001B56", "IL_0050", "060006EF")
        require(failure.full_name == "System.Number::ThrowFormatException" and
                failure.signature.hex() == "1001010115118700011e00" and
                prefix == "fe167300001b6fef060006" and
                core.blob(core.row(27, 0x73)[0]).hex() == "15118700011e00" and
                core.type_name(0x1c0) == "System.ReadOnlySpan`1", "wrong ReadOnlySpan<!!0> constraint")
    finally:
        core.close()


def build_dll(out_dir: Path, name: str, cs_source: str, oracle_methods=(), type_name="Entry"):
    proj_dir = out_dir / f"build_{name}"
    proj_dir.mkdir(parents=True, exist_ok=True)
    (proj_dir / f"{name}.cs").write_text(cs_source, encoding="utf-8")
    if oracle_methods:
        calls = "\n".join(
            f'        Console.WriteLine("{m}\\t" + string.Join("\\t", Array.ConvertAll(xs, {type_name}.{m})));'
            for m in oracle_methods
        )
        prog = f"""using System;
public static class OracleRunner
{{
    public static void Main()
    {{
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14")
            throw new Exception("wrong runtime");
        int[] xs = new int[] {{ 0, 1, -1, int.MinValue, int.MaxValue }};
{calls}
    }}
}}
"""
        (proj_dir / "Program.cs").write_text(prog, encoding="utf-8")
    sdk = Path(shutil.which("dotnet")).resolve().parent
    compiler = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    references = sdk / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    dll = proj_dir / f"{name}.dll"
    command = [
        "dotnet", str(compiler), "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
        "-optimize+", "-deterministic+", "-out:" + str(dll),
        "-target:exe" if oracle_methods else "-target:library",
        *["-r:" + str(path) for path in sorted(references.glob("*.dll"))],
        *[str(path) for path in sorted(proj_dir.glob("*.cs"))],
    ]
    r = subprocess.run(command, cwd=proj_dir, capture_output=True, text=True, timeout=300)
    require(r.returncode == 0, f"csc {name} failed:\n{r.stdout}\n{r.stderr}")
    if oracle_methods:
        dll.with_suffix(".runtimeconfig.json").write_text(json.dumps({
            "runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                               "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}
        }), encoding="utf-8")
    require(dll.exists(), f"missing built {dll}")
    oracle = {}
    if oracle_methods:
        ro = subprocess.run(["dotnet", str(dll)], cwd=proj_dir, capture_output=True, text=True, timeout=180)
        require(ro.returncode == 0, f"dotnet oracle {name} failed:\n{ro.stdout}\n{ro.stderr}")
        for line in ro.stdout.strip().splitlines():
            parts = line.split("\t")
            oracle[parts[0]] = [int(v) for v in parts[1:]]
        require(set(oracle) == set(oracle_methods), f"incomplete oracle for {name}: {oracle}")
    return dll, oracle


def capture_dual(hosts: Path, deps, out_dir: Path, dll: Path, label: str, methods, oracle=None, type_name="Entry"):
    out_dir.mkdir(parents=True, exist_ok=True)
    cases_path = out_dir / f"{label}.cases.tsv"
    expected_map = {}
    lines = []
    for m in methods:
        vals = oracle[m] if (oracle and m in oracle) else [0] * len(INPUTS)
        expected_map[m] = vals
        lines.append(f"{type_name}\t{m}\t" + "\t".join(str(v) for v in vals))
    cases_path.write_text("\n".join(lines) + "\n", encoding="ascii")

    disp_path = out_dir / f"{label}.dispatch.tsv"
    mng_path = out_dir / f"{label}.managed.tsv"
    dep_args = []
    for d in deps:
        dep_args.extend(["--load", str(d)])

    results = []
    for host_name in ("priority_plain", "bcl_audit_host"):
        cmd = [str(hosts / f"{host_name}.exe"), *dep_args, str(dll), str(cases_path)]
        if host_name == "bcl_audit_host":
            cmd.extend([str(disp_path), str(mng_path)])
        proc = subprocess.run(cmd, capture_output=True, timeout=180)
        raw_log = proc.stdout + proc.stderr
        (out_dir / f"{label}.{host_name}.log").write_bytes(raw_log)
        results.append((proc.returncode, raw_log))
    require(results[0] == results[1],
            f"{label}: plain != audit discrepancy (rc={results[0][0]}/{results[1][0]})")

    status, raw_bytes = results[0]
    log = raw_bytes.decode("utf-8")
    require("sentinel overwritten" not in log and
            f"methods={len(methods)} rows={len(methods) * len(INPUTS)} " in log,
            f"{label}: incomplete host run (rc={status}):\n{log}")
    actual = {(m, x): (v, 0) for m in methods for x, v in zip(INPUTS, expected_map[m])}
    failures = set()
    pattern = rf"{re.escape(type_name)}::(\w+) input=(-?\d+) expected=(-?\d+) actual=(-?\d+) status=(\d+)"
    for method, x, wanted, got, code in re.findall(pattern, log):
        key = (method, int(x))
        require(key not in failures and actual[key] == (int(wanted), 0),
                f"{label}: unexpected mismatch row {key} wanted={wanted}")
        failures.add(key)
        actual[key] = (int(got), int(code))
    passed = [m for m in methods if not any((m, x) in failures for x in INPUTS)]
    require(status == int(bool(failures)) and
            re.findall(rf"PASS {re.escape(type_name)}::(\w+) 5", log) == passed,
            f"{label}: bad host pass counters:\n{log}")

    dispatch = [line.split("\t") for line in disp_path.read_text(encoding="utf-8").splitlines()]
    managed_rows = [line.split("\t") for line in mng_path.read_text(encoding="utf-8").splitlines()]
    frames = [item for item in parse_events(managed_rows, virtual_calls=VIRTUAL_CALLS) if isinstance(item, LinkedFrame)]
    return actual, dispatch, frames, log


def walk_events(frame: LinkedFrame):
    for ev in frame.events():
        yield ev


def legacy_dispatch(rows):
    # The dispatch name is the caller. AppDomain IDs encode PlatformOp and
    # domain_platform_tag (appdomain.cpp / appdomain.h) in the operand.
    ids = {0x20000021, 0x20000022, *range(0x20000025, 0x20000031)}
    return [row for row in rows if row[2] == "10084" and int(row[3], 16) in ids]


def check_positive(label: str, values, dispatch, frames, caller: Path, oracle, core_path: Path):
    for name in NAMES:
        for x, expected in zip(INPUTS, oracle[name]):
            require(values[(name, x)] == (expected, 0),
                    f"{label} {name}({x}) got {values[(name, x)]}, expected {(expected, 0)}")

    # Ensure ZERO legacy 10084 shortcuts for OSPlatform / RuntimeInformation!
    legacy_rt = legacy_dispatch(dispatch)
    require(not legacy_rt, f"{label}: unexpected legacy 10084 shortcuts: {legacy_rt[:5]}")

    app = Image(caller, digest(caller))
    core = Image(core_path, CORE)
    try:
        roots = [f for f in frames if f.row[7].startswith(ORIGINS)]
        seen_entries = Counter()
        seen_nested = Counter()
        seen_services = Counter()
        seen_throws = Counter()
        seen_cctors = Counter()
        constrained_hits = 0

        for f in roots:
            entry, src, caller_tok, site, operand, tgt, tok, member = f.row
            require(src == app.sha and tgt == CORE and operand.startswith("0A"),
                    f"{label}: invalid root row {f.row}")
            code, ref = app.site(caller_tok, site, operand)
            body = core.method(tok)
            require(body.full_name == member and body.ordinary_il(),
                    f"{label}: target {tok} not ordinary CoreLib IL")
            seen_entries[tok] += 1
            if code.startswith("6f"):
                constrained_hits += 1
            for ev in walk_events(f):
                r = ev.row
                if ev.event == "service":
                    seen_services[r[7]] += 1
                elif ev.event == "throw":
                    seen_throws[r[7]] += 1
                elif ev.event == "enter":
                    seen_nested[r[7]] += 1
                    if r[4].startswith("04") and r[7].endswith("::.cctor"):
                        seen_cctors[r[7]] += 1

        # All 16 entry methods MUST be observed!
        missing = [f"{k} ({v})" for k, v in EXPECTED_ENTRIES.items() if seen_entries[k] == 0]
        require(not missing, f"{label}: missing CoreLib IL entry methods: {missing}")
        require(constrained_hits >= 3 * len(INPUTS), f"{label}: missing constrained callvirt hits ({constrained_hits})")

        # Key nested CoreLib IL & authentic service boundaries MUST be observed!
        for required_cctor in (
            "System.Runtime.InteropServices.OSPlatform::.cctor",
            "System.OrdinalIgnoreCaseComparer::.cctor",
            "System.Marvin::.cctor",
        ):
            require(seen_cctors[required_cctor] > 0, f"{label}: missing .cctor {required_cctor}")

        for required_il in (
            "System.Runtime.InteropServices.OSPlatform::.ctor",
            "System.Runtime.InteropServices.OSPlatform::get_Name",
            "System.ArgumentException::ThrowIfNullOrEmpty",
            "System.ArgumentException::ThrowNullOrEmptyException",
            "System.ArgumentNullException::ThrowIfNull",
            "System.ArgumentNullException::Throw",
            "System.ArgumentNullException::.ctor",
            "System.ArgumentException::.ctor",
            "System.Globalization.Ordinal::EqualsIgnoreCase_Scalar",
            "System.Text.Unicode.Utf16Utility::UInt32OrdinalIgnoreCaseAscii",
            "System.OrdinalIgnoreCaseComparer::GetHashCode",
            "System.Marvin::ComputeHash32OrdinalIgnoreCase",
            "System.Marvin::ComputeHash32OrdinalIgnoreCaseSlow",
            "System.Marvin::ComputeHash32",
            "System.Marvin::Block",
            "System.Marvin::GenerateSeed",
            "Interop::GetRandomBytes",
            "System.OperatingSystem::IsOSPlatform",
            "Interop+Kernel32::LoadLibraryEx",
            "System.Runtime.InteropServices.NativeLibrary::TryGetExport",
            "System.Runtime.InteropServices.NativeLibrary::GetSymbol",
            "System.Runtime.InteropServices.RuntimeInformation::MapMachineConstant",
            "System.Environment::get_OSVersion",
            "System.Environment::GetOSVersion",
            "Interop+NtDll::RtlGetVersionEx",
            "Interop+NtDll::RtlGetVersion",
            "System.Version::.ctor",
            "System.Runtime.CompilerServices.DefaultInterpolatedStringHandler::AppendLiteral",
            "System.Runtime.CompilerServices.DefaultInterpolatedStringHandler::AppendFormatted",
            "System.UInt32::TryFormat",
            "System.Buffers.Text.FormattingHelpers::CountDigits",
            "System.Numerics.BitOperations::Log2SoftwareFallback",
            "System.Numerics.BitOperations::get_Log2DeBruijn",
        ):
            require(seen_nested[required_il] > 0, f"{label}: missing nested CoreLib IL {required_il}")

        for required_svc in (
            "System.SR::GetResourceString",
            "Interop+BCrypt::BCryptGenRandom",
            "Interop+Kernel32::<LoadLibraryEx>g____PInvoke|164_0",
            "System.Runtime.InteropServices.NativeLibrary::<GetSymbol>g____PInvoke|4_0",
            "Interop+Kernel32::GetCurrentProcess",
            "Interop+NtDll::<RtlGetVersion>g____PInvoke|22_0",
            "System.String::.ctor",
            "System.Runtime.CompilerServices.RuntimeHelpers::GetSpanDataFrom",
        ):
            require(seen_services[required_svc] > 0, f"{label}: missing audited service {required_svc}")

        require(seen_throws["System.ArgumentNullException::Throw"] > 0, f"{label}: missing ArgumentNullException throw")
        require(seen_throws["System.ArgumentException::ThrowNullOrEmptyException"] > 0, f"{label}: missing ArgumentException throw")

        # Every root must have a matching 20000/20001 dispatch event
        disp_roots = [
            (r[0], r[1], r[3], r[4], r[5])
            for r in dispatch
            if len(r) >= 6 and r[2] in ("20000", "20001") and r[0].startswith(ORIGINS)
        ]
        mng_roots = [(f.row[7], f.row[3], f.row[6], f.row[0], f.row[2]) for f in roots]
        require(disp_roots == mng_roots, f"{label}: dispatch vs managed root mismatch ({len(disp_roots)} vs {len(mng_roots)})")

        print(
            f"PASS {label}: {len(values)} results, {len(roots)} public CoreLib IL entries "
            f"(all 16 entry points, {constrained_hits} constrained calls, {sum(seen_cctors.values())} cctors, "
            f"{sum(seen_services.values())} services, {sum(seen_throws.values())} throws, 0 legacy 10084)"
        )
    finally:
        app.close()
        core.close()


def check_refusals(hosts: Path, fx_rt: Path, fx_core: Path, fx_rtinfo: Path, out: Path, caller: Path):
    ref_dir = out / "refusals"
    ref_dir.mkdir(parents=True, exist_ok=True)

    # Duplicate copies (different filenames, identical content)
    dup_core = ref_dir / "CoreLibDup.dll"
    shutil.copyfile(fx_core, dup_core)
    dup_rt = ref_dir / "RuntimeDup.dll"
    shutil.copyfile(fx_rt, dup_rt)

    # Tampered copies (flip 1 byte in tail/padding area without breaking PE load)
    tampered_core = ref_dir / "TamperedCoreLib.dll"
    b = bytearray(fx_core.read_bytes())
    b[-1] ^= 0x01
    tampered_core.write_bytes(b)

    tampered_rt = ref_dir / "TamperedRuntime.dll"
    b = bytearray(fx_rt.read_bytes())
    b[-1] ^= 0x01
    tampered_rt.write_bytes(b)

    # Wrong signature caller: mutate RuntimeInformation::get_FrameworkDescription return type 0x0e -> 0x08 (int32)
    wrong_sig_caller = ref_dir / "WrongSigCaller.dll"
    src_bytes = bytearray(caller.read_bytes())
    img = Image(caller, digest(caller))
    try:
        mref_rid = None
        for r in range(1, img.counts[10] + 1):
            if img.string(img.row(10, r)[1]) == "get_FrameworkDescription":
                mref_rid = r
                break
        require(mref_rid is not None, "missing get_FrameworkDescription MemberRef")
        sig_blob_idx = img.row(10, mref_rid)[2]
        blob_off = img.streams["#Blob"][0] + sig_blob_idx
        require(src_bytes[blob_off : blob_off + 4] == bytes([3, 0, 0, 0x0e]), "unexpected FrameworkDescription sig")
        src_bytes[blob_off + 3] = 0x08
        wrong_sig_caller.write_bytes(src_bytes)

        # Wrong PKT caller: flip a byte of System.Runtime AssemblyRef PublicKeyToken
        wrong_pkt_caller = ref_dir / "WrongPktCaller.dll"
        pkt_bytes = bytearray(caller.read_bytes())
        rt_aref = None
        for r in range(1, img.counts[35] + 1):
            if img.string(img.row(35, r)[6]) == "System.Runtime":
                rt_aref = r
                break
        require(rt_aref is not None, "missing System.Runtime AssemblyRef")
        pkt_idx = img.row(35, rt_aref)[5]
        pkt_off = img.streams["#Blob"][0] + pkt_idx
        require(pkt_bytes[pkt_off] == 8, "unexpected PKT length")
        pkt_bytes[pkt_off + 1] ^= 0xFF
        wrong_pkt_caller.write_bytes(pkt_bytes)
    finally:
        img.close()

    matrix = [
        ("missing_corelib", [fx_rt], caller, NAMES),
        ("missing_runtime", [fx_core], caller, NAMES),
        ("duplicate_corelib", [fx_rt, fx_core, dup_core], caller, NAMES),
        ("duplicate_runtime", [fx_rt, dup_rt, fx_core], caller, NAMES),
        ("tampered_corelib", [fx_rt, tampered_core], caller, NAMES),
        ("tampered_runtime", [tampered_rt, fx_core], caller, NAMES),
        ("wrong_signature", [fx_rt, fx_core], wrong_sig_caller, ("RuntimeQueries",)),
        ("wrong_pkt", [fx_rt, fx_core], wrong_pkt_caller, ("RuntimeQueries", "PlatformsAndEquality")),
    ]
    for label, deps, test_dll, methods in matrix:
        vals, disp, frames, _ = capture_dual(hosts, deps, ref_dir, test_dll, label, methods)
        require(all(status == 5 for _, status in vals.values()),
                f"refusal {label} did not fail all calls with status=5: {vals}")
        rt_frames = [f for f in frames if f.row[7].startswith(ORIGINS)]
        require(not rt_frames, f"refusal {label} executed CoreLib runtime info frames: {rt_frames[:3]}")
        legacy_rt = legacy_dispatch(disp)
        require(not legacy_rt, f"refusal {label} downgraded to legacy 10084: {legacy_rt[:3]}")
        print(f"PASS refusal {label}: {len(vals)}/{len(vals)} status=5, 0 CoreLib frames, 0 legacy 10084")


def check_rtinfo_facade_forwarding(hosts: Path, fx_rt: Path, fx_rtinfo: Path, fx_core: Path, out: Path):
    """Retarget a generated caller to the real forwarding facade.

    Roslyn resolves forwarded types back to System.Runtime. Reserve one
    AssemblyRef and one TypeRef in an unused field, then redirect those
    rows and the original interop type references without resizing the PE.
    """
    fdir = out / "rtinfo_facade"
    fdir.mkdir(parents=True, exist_ok=True)
    source = """using System;
using System.Runtime.InteropServices;
namespace Marker.System.Runtime.InteropServices.RuntimeInformation
{
    public class Reserve { public ConsoleColor OSPlatform; }
}
public static class FacadeEntry
{
    public static int DirectFacade(int x)
    {
        if (RuntimeInformation.FrameworkDescription != ".NET 10.0.14") return -1;
        if (RuntimeInformation.ProcessArchitecture != Architecture.X64) return -2;
        if (RuntimeInformation.OSArchitecture != Architecture.X64) return -3;
        if (!RuntimeInformation.OSDescription.StartsWith("Microsoft Windows ")) return -4;
        return x ^ 0x777;
    }
}
"""
    dll, _ = build_dll(fdir, "FacadeDirect", source)
    name = "System.Runtime.InteropServices.RuntimeInformation"
    data = bytearray(dll.read_bytes())
    image = Image(dll, digest(dll))
    provider = Image(fx_rtinfo, RTINFO)
    try:
        def patch(table, rid, col, value):
            start, stride, widths = image.tables[table]
            offset = start + (rid - 1) * stride + sum(widths[:col])
            data[offset:offset + widths[col]] = value.to_bytes(widths[col], "little")

        def string_index(text):
            start, size = image.streams["#Strings"]
            index = data.find(text.encode() + b"\0", start, start + size)
            require(index >= start, f"missing PE fixture string {text}")
            return index - start

        refs = {image.string(image.row(35, i)[6]): i for i in range(1, image.counts[35] + 1)}
        reserve = refs["System.Console"]
        runtime = refs["System.Runtime"]
        expected_key = hashlib.sha1(provider.blob(provider.row(32, 1)[6])).digest()[-8:][::-1]
        require(provider.assembly == name and provider.version == "10.0.0.0" and
                image.blob(image.row(35, runtime)[5]) == expected_key, "wrong facade identity")
        for col in range(6):
            patch(35, reserve, col, image.row(35, runtime)[col])
        patch(35, reserve, 6, string_index(name))
        redirected = set()
        for rid in range(1, image.counts[1] + 1):
            scope, ident, ns = image.row(1, rid)
            member = image.string(ident)
            if scope == (reserve << 2 | 2):
                require(member == "ConsoleColor", "unexpected reserve scope")
                patch(1, rid, 1, string_index("OSPlatform"))
                patch(1, rid, 2, string_index("System.Runtime.InteropServices"))
            elif image.string(ns) == "System.Runtime.InteropServices" and member in ("Architecture", "RuntimeInformation"):
                require(scope == (runtime << 2 | 2), "wrong original TypeRef")
                patch(1, rid, 0, reserve << 2 | 2)
                redirected.add(member)
        require(redirected == {"Architecture", "RuntimeInformation"}, "missing interop references")
    finally:
        image.close()
        provider.close()
    dll.write_bytes(data)
    fimg = Image(dll, digest(dll))
    try:
        require(fimg.string(fimg.row(35, reserve)[6]) == name, "missing facade AssemblyRef")
        members = {fimg.string(fimg.row(1, rid)[1]) for rid in range(1, fimg.counts[1] + 1)
                   if fimg.row(1, rid)[0] == (reserve << 2 | 2)}
        require(members == {"Architecture", "OSPlatform", "RuntimeInformation"}, "wrong facade TypeRefs")
    finally:
        fimg.close()

    # 1. Positive two-hop forwarding (forward + reverse order)
    for label, deps in (
        ("facade_2hop_fwd", [fx_rt, fx_rtinfo, fx_core]),
        ("facade_2hop_rev", [fx_core, fx_rtinfo, fx_rt]),
    ):
        vals, disp, frames, _ = capture_dual(hosts, deps, fdir, dll, label, ("DirectFacade",), oracle={"DirectFacade": [x ^ 0x777 for x in INPUTS]}, type_name="FacadeEntry")
        for x in INPUTS:
            require(vals[("DirectFacade", x)] == (x ^ 0x777, 0), f"{label}({x}) got {vals[('DirectFacade', x)]}")
        rt_roots = [f for f in frames if f.row[7].startswith("System.Runtime.InteropServices.RuntimeInformation::")]
        require(len(rt_roots) == 4 * len(INPUTS), f"{label}: expected 20 RuntimeInformation roots, got {len(rt_roots)}")
        legacy = legacy_dispatch(disp)
        require(not legacy, f"{label}: unexpected legacy 10084: {legacy[:3]}")
        print(f"PASS {label}: 5/5 ok, {len(rt_roots)} CoreLib RuntimeInformation roots (2-hop forwarding)")

    # 2. Refusal when 3rd facade is missing, duplicated, or tampered
    tampered_rtinfo = fdir / "TamperedRtInfo.dll"
    tb = bytearray(fx_rtinfo.read_bytes())
    tb[-1] ^= 0x01
    tampered_rtinfo.write_bytes(tb)
    dup_rtinfo = fdir / "DupRtInfo.dll"
    shutil.copyfile(fx_rtinfo, dup_rtinfo)

    for label, deps in (
        ("facade_missing_rtinfo", [fx_rt, fx_core]),
        ("facade_tampered_rtinfo", [fx_rt, tampered_rtinfo, fx_core]),
        ("facade_dup_rtinfo", [fx_rt, fx_rtinfo, dup_rtinfo, fx_core]),
    ):
        vals, disp, frames, _ = capture_dual(hosts, deps, fdir, dll, label, ("DirectFacade",), oracle={"DirectFacade": [x ^ 0x777 for x in INPUTS]}, type_name="FacadeEntry")
        require(all(status == 5 for _, status in vals.values()), f"{label} not refused: {vals}")
        require(not [f for f in frames if f.row[7].startswith(ORIGINS)], f"{label} ran CoreLib frames")
        require(not legacy_dispatch(disp), f"{label} used the legacy platform operation")
        print(f"PASS refusal {label}: 5/5 status=5")


def check_adjacent_regressions(hosts: Path, fx_rt: Path, fx_core: Path, out: Path):
    reg_dir = out / "regressions"
    reg_dir.mkdir(parents=True, exist_ok=True)

    # 1. Platform20.cs (bare-load standalone AND linked!)
    p20_src = (ROOT / "tests/compat/priority/Platform20.cs").read_text(encoding="utf-8")
    p20_methods = ("BoxedPlatform", "CompareObject", "SystemDescription")
    p20_dll, p20_oracle = build_dll(reg_dir, "Platform20", p20_src, p20_methods, "PlatformOverloadCases")

    # Bare-load standalone (NO framework deps -> must preserve standalone behavior!)
    bare_vals, _, _, _ = capture_dual(hosts, [], reg_dir, p20_dll, "p20_bare", p20_methods, oracle=p20_oracle, type_name="PlatformOverloadCases")
    for m in p20_methods:
        for x, exp in zip(INPUTS, p20_oracle[m]):
            require(bare_vals[(m, x)] == (exp, 0), f"Platform20 bare {m}({x}) got {bare_vals[(m, x)]} != {(exp, 0)}")
    print(f"PASS regression Platform20 bare-load: {len(bare_vals)}/15")

    # Linked ([System.Runtime, System.Private.CoreLib] -> OSPlatform & OSDescription execute CoreLib IL, 0 legacy 10084!)
    lnk_vals, lnk_disp, lnk_frames, _ = capture_dual(hosts, [fx_rt, fx_core], reg_dir, p20_dll, "p20_linked", p20_methods, oracle=p20_oracle, type_name="PlatformOverloadCases")
    for m in p20_methods:
        for x, exp in zip(INPUTS, p20_oracle[m]):
            require(lnk_vals[(m, x)] == (exp, 0), f"Platform20 linked {m}({x}) got {lnk_vals[(m, x)]} != {(exp, 0)}")
    legacy_p20 = legacy_dispatch(lnk_disp)
    require(not legacy_p20, f"Platform20 linked had legacy 10084: {legacy_p20[:3]}")
    rt_p20 = [f for f in lnk_frames if f.row[7].startswith(ORIGINS)]
    require(len(rt_p20) > 0, "Platform20 linked missing CoreLib OSPlatform/RuntimeInformation IL frames")
    print(f"PASS regression Platform20 linked: {len(lnk_vals)}/15, {len(rt_p20)} CoreLib IL frames, 0 legacy 10084")

    # 2. Environment17.cs (bare-load standalone AND linked!)
    e17_src = (ROOT / "tests/compat/priority/Environment17.cs").read_text(encoding="utf-8")
    e17_methods = ("ContextData", "MissingKey", "Switches", "Shape", "Machine", "Versions", "OperatingSystems", "Invalid", "ParseVersion")
    e17_dll, e17_oracle = build_dll(reg_dir, "Environment17", e17_src, e17_methods, "EnvironmentCases")

    e17_bare, _, _, _ = capture_dual(hosts, [], reg_dir, e17_dll, "e17_bare", e17_methods, oracle=e17_oracle, type_name="EnvironmentCases")
    for m in e17_methods:
        for x, exp in zip(INPUTS, e17_oracle[m]):
            require(e17_bare[(m, x)] == (exp, 0), f"Environment17 bare {m}({x}) got {e17_bare[(m, x)]} != {(exp, 0)}")
    print(f"PASS regression Environment17 bare-load: {len(e17_bare)}/45")

    e17_lnk, e17_disp, e17_frames, _ = capture_dual(hosts, [fx_rt, fx_core], reg_dir, e17_dll, "e17_linked", e17_methods, oracle=e17_oracle, type_name="EnvironmentCases")
    for m in e17_methods:
        for x, exp in zip(INPUTS, e17_oracle[m]):
            require(e17_lnk[(m, x)] == (exp, 0), f"Environment17 linked {m}({x}) got {e17_lnk[(m, x)]} != {(exp, 0)}")
    legacy_e17 = legacy_dispatch(e17_disp)
    require(not legacy_e17, f"Environment17 linked downgraded architecture to legacy 10084: {legacy_e17[:3]}")
    e17_rt = [f for f in e17_frames if f.row[7].startswith("System.Runtime.InteropServices.RuntimeInformation::")]
    require(len(e17_rt) >= 2 * len(INPUTS), f"Environment17 linked missing CoreLib RuntimeInformation frames ({len(e17_rt)})")
    print(f"PASS regression Environment17 linked: {len(e17_lnk)}/45, {len(e17_rt)} CoreLib RuntimeInformation frames")

    # 3. version_objects.py regression against z837 hosts
    vo_out = reg_dir / "version_objects"
    r = subprocess.run(
        [sys.executable, "-B", str(ROOT / "tests/compat/bcl_audit/version_objects.py"),
         "--hosts", str(hosts), "--runtime", str(fx_core.parent), "--out", str(vo_out)],
        capture_output=True, text=True, timeout=180,
    )
    require(r.returncode == 0, f"version_objects.py failed:\n{r.stdout}\n{r.stderr}")
    print(f"PASS regression version_objects.py: {r.stdout.strip()}")


def verify(hosts: Path, runtime: Path, out: Path, baseline: Path = None):
    out.mkdir(parents=True, exist_ok=True)
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=out, text=True, timeout=180).strip()
    require(sdk == "10.0.403", f"wrong SDK: {sdk}")
    fx_rt = runtime / "System.Runtime.dll"
    fx_core = runtime / "System.Private.CoreLib.dll"
    fx_rtinfo = runtime / "System.Runtime.InteropServices.RuntimeInformation.dll"
    require(digest(fx_core) == CORE, "wrong CoreLib digest")
    require(digest(fx_rt) == RUNTIME, "wrong System.Runtime digest")
    require(digest(fx_rtinfo) == RTINFO, "wrong RuntimeInformation facade digest")

    verify_virtual_calls(fx_core)
    source = Path(__file__).with_name("RuntimeInfoCases.cs").read_text(encoding="utf-8")
    caller, oracle = build_dll(out, "RuntimeInfoCases", source, NAMES, "Entry")

    # Verify compiled DLL contains constrained. OSPlatform callvirt Object::{ToString, GetHashCode, Equals}
    app = Image(caller, digest(caller))
    try:
        constrained_ops = 0
        for rid in range(1, app.counts[6] + 1):
            m = app.method(f"06{rid:06X}")
            if m.full_name == "Entry::ConstrainedVirtuals":
                il = m.code
                for i in range(len(il) - 6):
                    if il[i] == 0xFE and il[i + 1] == 0x16 and il[i + 6] == 0x6F:
                        constrained_ops += 1
        require(constrained_ops >= 6, f"expected >=6 constrained callvirts in ConstrainedVirtuals, got {constrained_ops}")
        print(f"VERIFIED RuntimeInfoCases.dll: {constrained_ops} constrained. OSPlatform callvirt sites")
    finally:
        app.close()

    if baseline:
        bvals, bdisp, bframes, _ = capture_dual(baseline, [fx_rt, fx_core], out / "baseline", caller, "before", NAMES, oracle=oracle)
        require(all(bvals[("RuntimeQueries", x)][1] == 5 for x in INPUTS),
                f"expected baseline RuntimeQueries status=5, got {[bvals[('RuntimeQueries', x)] for x in INPUTS]}")
        require(all(bvals[("ExceptionContracts", x)] in ((-2, 0), (-5, 0)) for x in INPUTS),
                f"expected baseline ExceptionContracts failure (-2/-5, 0), got {[bvals[('ExceptionContracts', x)] for x in INPUTS]}")
        require(all(bvals[("GcRootingAndCache", x)] == (-1, 0) for x in INPUTS),
                "the frozen baseline no longer reproduces lost OSPlatform roots")
        b_rt_frames = [f for f in bframes if f.row[7].startswith(ORIGINS)]
        b_legacy = legacy_dispatch(bdisp)
        require(not b_rt_frames and len(b_legacy) == 555,
                f"unexpected baseline audit: rt_frames={len(b_rt_frames)} legacy={len(b_legacy)}")
        print(f"PASS baseline reproduction (frozenNY20): RuntimeQueries 5/5 status=5, ExceptionContracts 5/5 wrong SR msg/HResult, {len(b_legacy)} legacy 10084 shortcuts, 0 CoreLib IL frames")

    for label, deps in (
        ("forward", [fx_rt, fx_core]),
        ("reverse", [fx_core, fx_rt]),
        ("coloaded", [fx_rt, fx_rtinfo, fx_core]),
    ):
        vals, disp, frames, _ = capture_dual(hosts, deps, out / label, caller, label, NAMES, oracle=oracle)
        check_positive(label, vals, disp, frames, caller, oracle, fx_core)

    check_rtinfo_facade_forwarding(hosts, fx_rt, fx_rtinfo, fx_core, out)
    check_refusals(hosts, fx_rt, fx_core, fx_rtinfo, out, caller)

    # C ABI v1 context lifecycle test
    ctx_exe = hosts / "rtinfo_context.exe"
    require(ctx_exe.exists(), f"missing {ctx_exe}")
    rc = subprocess.run(
        [
            str(ctx_exe), str(caller), str(fx_core), str(fx_rt),
            str(oracle["PlatformsAndEquality"][0]),
            str(oracle["RuntimeQueries"][0]),
            str(oracle["ExceptionContracts"][0]),
            str(oracle["GcRootingAndCache"][0]),
        ],
        capture_output=True, text=True, timeout=60,
    )
    require(rc.returncode == 0, f"rtinfo_context.exe failed (rc={rc.returncode}):\n{rc.stdout}\n{rc.stderr}")
    print(rc.stdout.strip())

    check_adjacent_regressions(hosts, fx_rt, fx_core, out)
    print("ALL z837 RUNTIME INFO CHECKS PASSED")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out", "baseline"):
        parser.add_argument("--" + option, type=Path, required=option != "baseline")
    verify(**{k: p.resolve() if p else None for k, p in vars(parser.parse_args()).items()})
