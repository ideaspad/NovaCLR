"""Differential and BCL-audit verification for deterministic seeded System.Random(int) via .NET 10.0.14 CoreLib IL.

Run:
  python -B tests/compat/bcl_audit/random_seeded.py --hosts DIR --runtime FX --out NEW [--baseline OLD]
"""
import argparse
from collections import Counter
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
REPO = ROOT
sys.path.insert(0, str(REPO / "tests/compat/bcl_audit"))
sys.path.insert(0, str(REPO / "tools/compat/bcl_audit"))

from joint_pe import Image
from linked_events import LinkedFrame, parse_events

CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
FACADE = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
IMAGES = {"System.Runtime.dll": FACADE, "System.Private.CoreLib.dll": CORE}
INPUTS = (0, 1, -1, -2147483648, 2147483647)

NAMES = (
    "EdgeSeeds",
    "IntRanges",
    "Int64Ranges",
    "FloatingBits",
    "BytesArrayAndSpan",
    "DeterminismInterleaved",
    "ValidationFaults",
    "GcLifetime",
    "Recover",
)
RANDOM_NAMES = tuple(n for n in NAMES if n != "Recover")

REQUIRED_RANDOM_ROOTS = {
    "06001C4C": "System.Random::.ctor",
    "06001C4F": "System.Random::Next",
    "06001C50": "System.Random::Next",
    "06001C51": "System.Random::Next",
    "06001C52": "System.Random::NextInt64",
    "06001C53": "System.Random::NextInt64",
    "06001C54": "System.Random::NextInt64",
    "06001C55": "System.Random::NextSingle",
    "06001C56": "System.Random::NextDouble",
    "06001C57": "System.Random::NextBytes",
    "06001C58": "System.Random::NextBytes",
}

REQUIRED_NESTED_IL = {
    "System.Object::.ctor",
    "System.Random::ThrowMinMaxValueSwapped",
    "System.Random+ImplBase::.ctor",
    "System.Random+CompatSeedImpl::.ctor",
    "System.Random+CompatSeedImpl::Next",
    "System.Random+CompatSeedImpl::NextInt64",
    "System.Random+CompatSeedImpl::NextUInt64",
    "System.Random+CompatSeedImpl::NextDouble",
    "System.Random+CompatSeedImpl::NextSingle",
    "System.Random+CompatSeedImpl::NextBytes",
    "System.Random+CompatPrng::EnsureInitialized",
    "System.Random+CompatPrng::Initialize",
    "System.Random+CompatPrng::Sample",
    "System.Random+CompatPrng::NextBytes",
    "System.Random+CompatPrng::InternalSample",
    "System.Random+CompatPrng::GetSampleForLargeRange",
    "System.Math::Abs",
    "System.Numerics.BitOperations::Log2Ceiling",
    "System.Numerics.BitOperations::Log2",
    "System.Numerics.BitOperations::Log2SoftwareFallback",
    "System.Numerics.BitOperations::get_Log2DeBruijn",
    "System.Numerics.BitOperations::PopCount",
    "System.Numerics.BitOperations::<PopCount>g__SoftwareFallback|23_0",
    "System.ArgumentOutOfRangeException::ThrowIfNegative",
    "System.ArgumentOutOfRangeException::ThrowNegative",
    "System.Int32::IsNegative",
    "System.Int64::IsNegative",
    "System.ThrowHelper::ThrowArgumentNullException",
    "System.ThrowHelper::GetArgumentName",
    "System.SR::UsingResourceKeys",
    "System.SR::Format",
    "System.SR::get_Argument_MinMaxValue",
    "System.SR::get_ArgumentOutOfRange_Generic_MustBeNonNegative",
}


def require(cond, msg):
    if not cond:
        raise AssertionError(msg)


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build_cs(project_dir: Path, assembly: str, source: str) -> Path:
    project_dir.mkdir(parents=True, exist_ok=True)
    (project_dir / f"{assembly}.cs").write_text(source, encoding="utf-8")
    (project_dir / f"{assembly}.csproj").write_text(
        "<Project Sdk=\"Microsoft.NET.Sdk\">\n"
        "  <PropertyGroup>\n"
        "    <OutputType>Exe</OutputType>\n"
        "    <TargetFramework>net10.0</TargetFramework>\n"
        "    <LangVersion>14</LangVersion>\n"
        "    <ImplicitUsings>disable</ImplicitUsings>\n"
        "    <Nullable>disable</Nullable>\n"
        "    <DebugType>none</DebugType>\n"
        "    <Deterministic>true</Deterministic>\n"
        "    <PathMap>$(MSBuildProjectDirectory)=/_</PathMap>\n"
        "  </PropertyGroup>\n"
        "</Project>\n",
        encoding="utf-8",
    )
    env = dict(os.environ)
    env["DOTNET_CLI_HOME"] = str(project_dir.parent / ".dotnet")
    env["NUGET_PACKAGES"] = str(project_dir.parent / ".nuget")
    env["DOTNET_CLI_TELEMETRY_OPTOUT"] = "1"
    env["DOTNET_SKIP_FIRST_TIME_EXPERIENCE"] = "1"
    subprocess.run(
        ["dotnet", "build", str(project_dir / f"{assembly}.csproj"), "-c", "Release", "--nologo", "-v:q"],
        cwd=project_dir,
        env=env,
        check=True,
        timeout=180,
    )
    return project_dir / "bin/Release/net10.0" / f"{assembly}.dll"


def run_oracle(out: Path, dll: Path, class_name: str, names):
    proc = subprocess.run(
        ["dotnet", "exec", "--fx-version", "10.0.14", str(dll)],
        capture_output=True,
        check=True,
        timeout=120,
    )
    core_loc = proc.stderr.decode("utf-8").strip().splitlines()[0]
    require(digest(Path(core_loc)) == CORE, f"wrong oracle CoreLib: {core_loc}")
    (out / f"{class_name}.oracle.tsv").write_bytes(proc.stdout)
    oracle = {}
    for line in proc.stdout.decode("ascii").splitlines():
        parts = line.split("\t")
        require(len(parts) == 7 and parts[0] == class_name, f"bad oracle line: {line}")
        oracle[parts[1]] = [int(v) for v in parts[2:]]
    require(tuple(oracle.keys()) == tuple(names), f"oracle methods mismatch: {list(oracle.keys())}")
    return oracle


def load_args(images):
    result = []
    for img in images:
        result.extend(["--load", str(img)])
    return result


def run_dual(hosts: Path, images, out: Path, caller: Path, label: str, class_name: str, names, oracle):
    cases = out / f"{label}.tsv"
    cases.write_text(
        "".join(f"{class_name}\t{n}\t" + "\t".join(map(str, oracle[n])) + "\n" for n in names),
        encoding="ascii",
    )
    dispatch = out / f"{label}.dispatch.tsv"
    managed = out / f"{label}.managed.tsv"
    results = []
    for host in ("priority_plain", "bcl_audit_host"):
        traces = [str(dispatch), str(managed)] if host == "bcl_audit_host" else []
        proc = subprocess.run(
            [str(hosts / f"{host}.exe"), *load_args(images), str(caller), str(cases), *traces],
            capture_output=True,
            timeout=240,
        )
        log = proc.stdout + proc.stderr
        (out / f"{label}.{host}.log").write_bytes(log)
        results.append((proc.returncode, log))
    require(results[0] == results[1], f"{label}: priority_plain vs bcl_audit_host mismatch")
    rc, raw_log = results[0]
    log = raw_log.decode("utf-8")
    require("sentinel overwritten" not in log, f"{label}: sentinel overwritten")
    require(f"methods={len(names)} rows={len(names) * 5} " in log, f"{label}: incomplete replay")
    actual = {(n, x): (v, 0) for n in names for x, v in zip(INPUTS, oracle[n])}
    pat = re.compile(rf"{re.escape(class_name)}::(\w+) input=(-?\d+) expected=(-?\d+) actual=(-?\d+) status=(\d+)")
    for m, x, _, got, code in pat.findall(log):
        actual[m, int(x)] = (int(got), int(code))
    disp_rows = [l.split("\t") for l in dispatch.read_text(encoding="utf-8").splitlines()] if dispatch.exists() else []
    mgd_rows = [l.split("\t") for l in managed.read_text(encoding="utf-8").splitlines()] if managed.exists() else []
    return rc, log, actual, disp_rows, mgd_rows, dispatch.read_bytes(), managed.read_bytes()


def verify_virtual_bindings(core_path: Path, mgd_rows):
    """Independently verify against CoreLib PE that every local operand!=token edge is a callvirt ImplBase->CompatSeedImpl."""
    core = Image(core_path, CORE)
    try:
        vcalls = set()
        for f in mgd_rows:
            if len(f) == 9 and f[4].startswith("06") and f[4] != f[6] and f[1] == f[5] == CORE:
                caller_tok, site_il, op_tok, target_tok, target_name = f[2], f[3], f[4], f[6], f[7]
                code, _ = core.site(caller_tok, site_il, op_tok)
                require(code.startswith("6f"), f"virtual binding {caller_tok} {site_il} not callvirt: {code}")
                base_m = core.method(op_tok)
                impl_m = core.method(target_tok)
                require(
                    base_m.full_name.startswith("System.Random+ImplBase::")
                    and impl_m.full_name.startswith("System.Random+CompatSeedImpl::")
                    and impl_m.full_name == target_name
                    and base_m.name == impl_m.name
                    and base_m.signature == impl_m.signature
                    and impl_m.ordinary_il(),
                    f"invalid virtual binding {base_m.full_name} -> {impl_m.full_name}",
                )
                vcalls.add(tuple(f[1:8]))
        return vcalls
    finally:
        core.close()


def audit_positive(label: str, caller: Path, core_path: Path, rc, actual, disp_rows, mgd_rows, oracle):
    require(rc == 0, f"{label}: non-zero exit code {rc}")
    for name in NAMES:
        for x, exp in zip(INPUTS, oracle[name]):
            require(actual[name, x] == (exp, 0), f"{label}: {name}({x}) got {actual[name, x]} != ({exp}, 0)")
    vcalls = verify_virtual_bindings(core_path, mgd_rows)
    require(len(vcalls) == 14, f"{label}: expected 14 PE-verified ImplBase->CompatSeedImpl virtual bindings, got {len(vcalls)}")

    # Verify parse_events succeeds cleanly with exact PE-verified virtual_calls.
    frames = list(parse_events(mgd_rows, virtual_calls=vcalls))

    # Negative check: dropping any virtual binding MUST cause parse_events to reject.
    dropped = False
    try:
        list(parse_events(mgd_rows, virtual_calls=set()))
    except ValueError:
        dropped = True
    require(dropped, f"{label}: parse_events failed to reject unverified virtual call")

    app = Image(caller, digest(caller))
    core = Image(core_path, CORE)
    try:
        rand_roots = [f for f in frames if isinstance(f, LinkedFrame) and f.row[7].startswith("System.Random::")]
        require(len(rand_roots) == 675, f"{label}: expected 675 System.Random roots, got {len(rand_roots)}")

        seen_root_tokens = {}
        entered_il = Counter()
        services = Counter()
        throws = Counter()
        ev_kinds = Counter()
        for fr in rand_roots:
            entry, src, method, il, operand, tgt, tok, member = fr.row
            require(src == app.sha and operand.startswith("0A") and tgt == CORE, f"{label}: bad Random root {fr.row}")
            code, ref = app.site(method, il, operand)
            body = core.method(tok)
            require(body.full_name == member and body.ordinary_il(), f"{label}: bad Random CoreLib body {tok}")
            if tok == "06001C4C":
                require(code.startswith("73"), f"{label}: Random..ctor not newobj")
            else:
                require(code.startswith(("28", "6f")), f"{label}: Random method not call/callvirt")
            require(ref[0] == body.name, f"{label}: Random MemberRef name mismatch")
            seen_root_tokens[tok] = member
            for ev in fr.events():
                ev_kinds[ev.event] += 1
                if ev.event == "enter":
                    entered_il[ev.row[7]] += 1
                elif ev.event == "service":
                    services[ev.row[7]] += 1
                elif ev.event == "throw":
                    throws[(ev.row[6], ev.row[7])] += 1

        require(seen_root_tokens == REQUIRED_RANDOM_ROOTS,
                f"{label}: missing Random entries: {set(REQUIRED_RANDOM_ROOTS) - set(seen_root_tokens)}")
        missing_nested = REQUIRED_NESTED_IL - set(entered_il.keys())
        require(not missing_nested, f"{label}: missing nested CoreLib IL calls: {sorted(missing_nested)}")
        require(ev_kinds["enter"] == ev_kinds["return"] + ev_kinds["unwind"], f"{label}: unbalanced enter/exit")
        require(throws == {
            ("06000CA8", "System.ArgumentOutOfRangeException::ThrowNegative"): 20,
            ("06001C63", "System.Random::ThrowMinMaxValueSwapped"): 15,
            ("06002473", "System.ThrowHelper::ThrowArgumentNullException"): 5,
        }, f"{label}: unexpected throw distribution {dict(throws)}")

        # Match dispatch.tsv 20000/20001 entries for System.Random against audited roots, and verify 0 legacy Random dispatches.
        rand_disp = [(r[0], r[1], r[2], r[3], r[4], r[5]) for r in disp_rows if r[0].startswith("System.Random::")]
        expected_disp = [
            (f.row[7], f.row[3], "20001" if f.outcome == "unwind" else "20000", f.row[6], f.row[0], f.row[2])
            for f in rand_roots
        ]
        require(rand_disp == expected_disp, f"{label}: dispatch.tsv Random entries mismatch audited roots")
        print(
            f"PASS {label}: 9/9 methods 45/45 rows, {len(rand_roots)} Random roots "
            f"(11/11 entries, {len(entered_il)} distinct CoreLib IL bodies, "
            f"{ev_kinds['enter']} enters = {ev_kinds['return']} returns + {ev_kinds['unwind']} unwinds, "
            f"{ev_kinds['throw']} throws, {ev_kinds['service']} services, {len(vcalls)} virtual overrides)"
        )
    finally:
        app.close()
        core.close()


def tamper_core_il(core_path: Path, out: Path) -> Path:
    """Flip 1 byte in System.Random+CompatPrng::InternalSample IL in a private CoreLib copy."""
    core = Image(core_path, CORE)
    try:
        tok = next(
            f"06{i:06X}" for i in range(1, core.counts[6] + 1)
            if core.method(f"06{i:06X}").full_name == "System.Random+CompatPrng::InternalSample"
        )
        m = core.method(tok)
        hdr = core.offset(m.rva)
        off = hdr + (12 if (core.data[hdr] & 3) == 3 else 1)
    finally:
        core.close()
    data = bytearray(core_path.read_bytes())
    data[off] ^= 0xFF
    dst = out / "tampered_core_il" / core_path.name
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(data)
    return dst


def tamper_core_sealed(core_path: Path, out: Path) -> Path:
    """Clear Sealed flag (0x0100) on System.Random+CompatSeedImpl in a private CoreLib copy."""
    core = Image(core_path, CORE)
    try:
        rid = next(
            i for i in range(1, core.counts[2] + 1)
            if core.type_name(i) == "System.Random+CompatSeedImpl"
        )
        start, stride, _ = core.tables[2]
        pos = start + stride * (rid - 1)
        flags = int.from_bytes(core.data[pos:pos + 4], "little")
        require((flags & 0x0100) != 0, "CompatSeedImpl missing Sealed flag")
        new_flags = (flags & ~0x0100).to_bytes(4, "little")
    finally:
        core.close()
    data = bytearray(core_path.read_bytes())
    data[pos:pos + 4] = new_flags
    dst = out / "tampered_core_sealed" / core_path.name
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(data)
    return dst


def tamper_core_rva_flag(core_path: Path, out: Path) -> Path:
    """Clear HasFieldRVA flag (0x0100) on BitOperations.Log2DeBruijn field in a private CoreLib copy."""
    core = Image(core_path, CORE)
    try:
        tok = next(
            f"06{i:06X}" for i in range(1, core.counts[6] + 1)
            if core.method(f"06{i:06X}").full_name == "System.Numerics.BitOperations::get_Log2DeBruijn"
        )
        m = core.method(tok)
        require(m.code[0] == 0x7F, "expected ldsflda at get_Log2DeBruijn IL_0000")
        field_rid = int.from_bytes(m.code[1:5], "little") & 0xFFFFFF
        start, stride, _ = core.tables[4]
        pos = start + stride * (field_rid - 1)
        flags = int.from_bytes(core.data[pos:pos + 2], "little")
        require((flags & 0x0100) != 0, "Log2DeBruijn missing HasFieldRVA flag")
        new_flags = (flags & ~0x0100).to_bytes(2, "little")
    finally:
        core.close()
    data = bytearray(core_path.read_bytes())
    data[pos:pos + 2] = new_flags
    dst = out / "tampered_core_rva_flag" / core_path.name
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(data)
    return dst


def mutate_core_live_il(core_path: Path, out: Path) -> Path:
    """Valid semantic mutation: change MSEED constant (161803398 -> 161803399) in CompatPrng::Initialize."""
    core = Image(core_path, CORE)
    try:
        tok = next(
            f"06{i:06X}" for i in range(1, core.counts[6] + 1)
            if core.method(f"06{i:06X}").full_name == "System.Random+CompatPrng::Initialize"
        )
        m = core.method(tok)
        needle = b"\x20" + (161803398).to_bytes(4, "little")  # ldc.i4 161803398 (MSEED)
        rel = m.code.find(needle)
        require(rel >= 0, "missing ldc.i4 161803398 (MSEED) in CompatPrng::Initialize")
        hdr = core.offset(m.rva)
        off = hdr + (12 if (core.data[hdr] & 3) == 3 else 1) + rel + 1
    finally:
        core.close()
    data = bytearray(core_path.read_bytes())
    data[off] ^= 0x01  # 161803399
    dst = out / "live_mutate_il" / core_path.name
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(data)
    return dst


def mutate_core_live_debruijn(core_path: Path, out: Path) -> Path:
    """Valid semantic mutation: perturb BitOperations.Log2DeBruijn FieldRVA entries [1..31] in a private CoreLib copy."""
    core = Image(core_path, CORE)
    try:
        tok = next(
            f"06{i:06X}" for i in range(1, core.counts[6] + 1)
            if core.method(f"06{i:06X}").full_name == "System.Numerics.BitOperations::get_Log2DeBruijn"
        )
        m = core.method(tok)
        require(m.code[0] == 0x7F, "expected ldsflda at get_Log2DeBruijn IL_0000")
        field_rid = int.from_bytes(m.code[1:5], "little") & 0xFFFFFF
        rva = next(core.row(29, i)[0] for i in range(1, core.counts[29] + 1) if core.row(29, i)[1] == field_rid)
        off = core.offset(rva)
    finally:
        core.close()
    data = bytearray(core_path.read_bytes())
    for i in range(1, 32):
        data[off + i] ^= 0x01
    dst = out / "live_mutate_debruijn" / core_path.name
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(data)
    return dst


def tamper_caller_sig(caller: Path, out: Path) -> Path:
    """Swap Random::Next() MemberRef signature blob to Random::Next(int) in a private copy."""
    app = Image(caller, digest(caller))
    try:
        next0 = next(
            i for i in range(1, app.counts[10] + 1)
            if app.reference(f"0A{i:06X}")[:2] == ("Next", "200008")
        )
        next1 = next(
            i for i in range(1, app.counts[10] + 1)
            if app.reference(f"0A{i:06X}")[:2] == ("Next", "20010808")
        )
        start, stride, widths = app.tables[10]
        pos = start + stride * (next0 - 1) + sum(widths[:2])
        new_sig = app.row(10, next1)[2].to_bytes(widths[2], "little")
    finally:
        app.close()
    data = bytearray(caller.read_bytes())
    data[pos:pos + widths[2]] = new_sig
    dst = out / "tampered_caller_sig" / caller.name
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(data)
    return dst


UNSEEDED_SOURCE = """using System;
public static class UnseededProbe
{
    public static int DefaultCtor(int x) => new Random().Next() ^ x;
    public static int SharedProp(int x) => Random.Shared.Next() ^ x;
    public static int Recover(int x) => x ^ 0x5A5A;
    public static void Main()
    {
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("UnseededProbe\\tDefaultCtor\\t0\\t0\\t0\\t0\\t0");
        Console.WriteLine("UnseededProbe\\tSharedProp\\t0\\t0\\t0\\t0\\t0");
        Console.WriteLine("UnseededProbe\\tRecover\\t" + string.Join("\\t", Array.ConvertAll(inputs, Recover)));
    }
}
"""


def check_refusals(hosts: Path, fx, out: Path, caller: Path, oracle):
    bad_il = tamper_core_il(fx[1], out)
    bad_sealed = tamper_core_sealed(fx[1], out)
    bad_rva_flag = tamper_core_rva_flag(fx[1], out)
    bad_sig = tamper_caller_sig(caller, out)

    matrix = [
        ("bare", [], caller, RANDOM_NAMES),
        ("no_core", [fx[0]], caller, RANDOM_NAMES),
        ("no_runtime", [fx[1]], caller, RANDOM_NAMES),
        ("tampered_core_il", [fx[0], bad_il], caller, RANDOM_NAMES),
        ("tampered_core_sealed", [fx[0], bad_sealed], caller, RANDOM_NAMES),
        ("tampered_core_rva_flag", [fx[0], bad_rva_flag], caller, RANDOM_NAMES),
        ("tampered_caller_sig", fx, bad_sig, ("EdgeSeeds",)),
    ]
    for label, images, test_dll, must_refuse in matrix:
        sub_names = (*must_refuse, "Recover")
        rc, _, actual, _, mgd_rows, _, _ = run_dual(
            hosts, images, out, test_dll, label, "RandomSeeded", sub_names, oracle
        )
        require(rc != 0, f"{label}: unexpectedly succeeded")
        for m in must_refuse:
            for x in INPUTS:
                status = actual[m, x][1]
                require(status in (3, 4, 5), f"{label}: {m}({x}) unexpected status {status}")
        for x, exp in zip(INPUTS, oracle["Recover"]):
            require(actual["Recover", x] == (exp, 0), f"{label}: same-context Recover({x}) failed")
        rand_events = [r for r in mgd_rows if len(r) >= 8 and r[7].startswith("System.Random::")]
        require(not rand_events, f"{label}: leaked {len(rand_events)} Random managed events on refusal")

    # Unseeded new Random() and Random.Shared must remain cleanly refused (never fake determinism),
    # while same-context Recover succeeds 5/5.
    unseeded_dll = build_cs(out / "unseeded_probe", "UnseededProbe", UNSEEDED_SOURCE)
    unseeded_oracle = run_oracle(out, unseeded_dll, "UnseededProbe", ("DefaultCtor", "SharedProp", "Recover"))
    rc, _, actual, _, mgd_rows, _, _ = run_dual(
        hosts, fx, out, unseeded_dll, "unsupported_unseeded", "UnseededProbe",
        ("DefaultCtor", "SharedProp", "Recover"), unseeded_oracle
    )
    require(rc != 0, "unsupported_unseeded unexpectedly succeeded")
    for m in ("DefaultCtor", "SharedProp"):
        for x in INPUTS:
            require(actual[m, x][1] == 5, f"unsupported_unseeded: {m}({x}) status={actual[m, x][1]} != 5")
    for x, exp in zip(INPUTS, unseeded_oracle["Recover"]):
        require(actual["Recover", x] == (exp, 0), f"unsupported_unseeded: Recover({x}) failed")
    rand_events = [r for r in mgd_rows if len(r) >= 8 and r[7].startswith("System.Random::")]
    require(not rand_events, f"unsupported_unseeded leaked {len(rand_events)} Random managed events")

    # Observable live-IL & live-FieldRVA execution proofs: mutating CoreLib CompatPrng::InternalSample
    # constant or BitOperations.Log2DeBruijn RVA bytes must change runtime output (status=0, value != oracle).
    mut_il = mutate_core_live_il(fx[1], out)
    rc, _, actual, _, _, _, _ = run_dual(
        hosts, [fx[0], mut_il], out, caller, "live_mutate_il", "RandomSeeded", ("EdgeSeeds",), oracle
    )
    require(rc != 0, "live_mutate_il: EdgeSeeds unexpectedly matched unmutated oracle")
    changed_il = sum(
        1 for x, exp in zip(INPUTS, oracle["EdgeSeeds"])
        if actual["EdgeSeeds", x][1] == 0 and actual["EdgeSeeds", x][0] != exp
    )
    require(changed_il == len(INPUTS), f"live_mutate_il: expected 5 changed status=0 outputs, got {changed_il}")

    mut_rva = mutate_core_live_debruijn(fx[1], out)
    rc, _, actual, _, _, _, _ = run_dual(
        hosts, [fx[0], mut_rva], out, caller, "live_mutate_debruijn", "RandomSeeded",
        ("EdgeSeeds", "Int64Ranges"), oracle
    )
    require(rc != 0, "live_mutate_debruijn: Int64Ranges unexpectedly matched unmutated oracle")
    for x, exp in zip(INPUTS, oracle["EdgeSeeds"]):
        require(actual["EdgeSeeds", x] == (exp, 0), "live_mutate_debruijn: EdgeSeeds should remain unaffected")
    changed_rva = sum(
        1 for x, exp in zip(INPUTS, oracle["Int64Ranges"])
        if actual["Int64Ranges", x][1] == 0 and actual["Int64Ranges", x][0] != exp
    )
    require(changed_rva == len(INPUTS), f"live_mutate_debruijn: expected 5 changed status=0 outputs, got {changed_rva}")

    print(
        "PASS refusals + recovery + live-IL proofs: 8/8 refusal modes "
        "(bare, no_core, no_runtime, tampered_core_il, tampered_core_sealed, "
        "tampered_core_rva_flag, tampered_caller_sig, unsupported_unseeded) + "
        "2/2 live semantic mutation proofs (Initialize MSEED IL 5/5 changed, Log2DeBruijn RVA 5/5 changed)"
    )


def verify(hosts: Path, runtime: Path, out: Path, baseline: Path = None):
    out.mkdir(parents=True)
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=out, text=True, timeout=60).strip()
    require(sdk == "10.0.403", f"wrong SDK: {sdk}")
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "wrong .NET 10.0.14 framework digests")

    source = Path(__file__).with_name("RandomSeeded.cs").read_text(encoding="utf-8")
    caller = build_cs(out / "caller", "RandomSeeded", source)
    oracle = run_oracle(out, caller, "RandomSeeded", NAMES)

    if baseline:
        rc, _, actual, _, mgd_rows, _, _ = run_dual(
            baseline, fx, out, caller, "baseline", "RandomSeeded", NAMES, oracle
        )
        require(rc != 0, "baseline unexpectedly passed")
        for m in RANDOM_NAMES:
            for x in INPUTS:
                require(actual[m, x][1] == 5, f"baseline {m}({x}) unexpected status {actual[m, x][1]}")
        for x, exp in zip(INPUTS, oracle["Recover"]):
            require(actual["Recover", x] == (exp, 0), f"baseline Recover({x}) failed")
        rand_events = [r for r in mgd_rows if len(r) >= 8 and r[7].startswith("System.Random::")]
        require(not rand_events, "baseline unexpectedly emitted Random events")
        print(f"PASS baseline repro: 8/8 Random methods refused status=5 (40/45 mismatches), Recover 5/5 PASS, 0 Random events")

    fwd = run_dual(hosts, fx, out, caller, "forward", "RandomSeeded", NAMES, oracle)
    rev = run_dual(hosts, fx[::-1], out, caller, "reverse", "RandomSeeded", NAMES, oracle)
    audit_positive("forward", caller, fx[1], fwd[0], fwd[2], fwd[3], fwd[4], oracle)
    audit_positive("reverse", caller, fx[1], rev[0], rev[2], rev[3], rev[4], oracle)
    require(fwd[5] == rev[5] and fwd[6] == rev[6], "forward vs reverse dispatch/managed traces differ")

    check_refusals(hosts, fx, out, caller, oracle)
    print(f"ALL PASS RandomSeeded.dll sha256={digest(caller)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", type=Path, required=False, default=None)
    args = parser.parse_args()
    verify(
        args.hosts.resolve(),
        args.runtime.resolve(),
        args.out.resolve(),
        args.baseline.resolve() if args.baseline else None,
    )
