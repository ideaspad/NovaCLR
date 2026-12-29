"""TASK-042/054. Verify System.DateTimeOffset formatting and Unix-time conversions
execute original .NET 10.0.14 CoreLib IL.

Run with:
  python -B tests/compat/bcl_audit/date_time_offset_format.py --hosts HOSTS --runtime FX --out NEW
Optional:
  --source DateTimeOffsetFormat.cs --baseline FROZEN_HOSTS --recovery dto_format_recovery.exe
"""
import argparse
from collections import Counter
from contextlib import closing
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
REPO_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO_ROOT / "tools/compat/bcl_audit"))
sys.path.insert(0, str(REPO_ROOT / "tests/compat/bcl_audit"))

from joint_pe import Image
from linked_events import parse_events

CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
RUNTIME_SHA = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
INPUTS = (0, 1, -1, -2147483648, 2147483647)

NAMES = (
    "StandardStrings",
    "RoundTripRfcSortableUniversal",
    "OffsetsAndFractions",
    "LongCustomGrow",
    "TryFormatChars",
    "TryFormatUtf8",
    "CustomProviders",
    "ConstrainedObjectToString",
    "UnixTimeConversions",
    "InvalidFormatsAndUnixBounds",
    "Control",
)
FORMAT_NAMES = tuple(n for n in NAMES if n not in ("Control", "UnixTimeConversions"))
BARE_NAMES = ("StandardStrings", "RoundTripRfcSortableUniversal", "ConstrainedObjectToString", "UnixTimeConversions", "Control")

EXPECTED_FORMAT_ROOTS = frozenset({
    "060011AC",  # DateTimeOffset::ToString()
    "060011AD",  # DateTimeOffset::ToString(String)
    "060011AE",  # DateTimeOffset::ToString(IFormatProvider)
    "060011AF",  # DateTimeOffset::ToString(String, IFormatProvider)
    "060011B0",  # DateTimeOffset::TryFormat(Span<Char>, ...)
    "060011B1",  # DateTimeOffset::TryFormat(Span<Byte>, ...)
})

EXPECTED_UNIX_ROOTS = frozenset({
    "06001196",  # DateTimeOffset::FromUnixTimeSeconds
    "06001197",  # DateTimeOffset::FromUnixTimeMilliseconds
    "060011A8",  # DateTimeOffset::ToUnixTimeSeconds
    "060011A9",  # DateTimeOffset::ToUnixTimeMilliseconds
})

EXPECTED_ROOT_TOKENS = EXPECTED_FORMAT_ROOTS | EXPECTED_UNIX_ROOTS

# Legacy Builtin::DateValue (100D9) Op ids that MUST be zero under linked execution:
# Format=0x2B, TryFormat=0x3F, UnixSeconds=0x65, UnixMillis=0x66, FromSeconds=0x67, FromMillis=0x68.
FORBIDDEN_LEGACY_OPS = frozenset({
    "0000002B",
    "0000003F",
    "00000065",
    "00000066",
    "00000067",
    "00000068",
})

REQUIRED_MILESTONES = frozenset({
    "System.DateTimeOffset::get_ClockDateTime",
    "System.DateTimeOffset::get_Offset",
    "System.DateTimeOffset::get_UtcTicks",
    "System.DateTimeOffset::FromUnixTimeSeconds",
    "System.DateTimeOffset::FromUnixTimeMilliseconds",
    "System.DateTimeOffset::ToUnixTimeSeconds",
    "System.DateTimeOffset::ToUnixTimeMilliseconds",
    "System.DateTimeOffset::ToString",
    "System.DateTimeOffset::TryFormat",
    "System.DateTimeFormat::.cctor",
    "System.DateTimeFormat::Format",
    "System.DateTimeFormat::TryFormat",
    "System.DateTimeFormat::TryFormatO",
    "System.DateTimeFormat::TryFormatR",
    "System.DateTimeFormat::TryFormatS",
    "System.DateTimeFormat::TryFormatu",
    "System.DateTimeFormat::TryFormatInvariantG",
    "System.DateTimeFormat::PrepareFormatU",
    "System.DateTimeFormat::FormatCustomized",
    "System.DateTimeFormat::FormatCustomizedTimeZone",
    "System.DateTimeFormat::FormatCustomizedRoundripTimeZone",
    "System.DateTimeFormat::FormatFraction",
    "System.DateTimeFormat::FormatDigits",
    "System.DateTimeFormat::AppendChar",
    "System.DateTimeFormat::AppendString",
    "System.DateTimeFormat::ParseQuoteString",
    "System.DateTimeFormat::ParseRepeatPattern",
    "System.DateTimeFormat::ExpandStandardFormatToCustomPattern",
    "System.Globalization.TimeSpanParse::Pow10UpToMaxFractionDigits",
    "System.Int32::TryFormat",
    "System.Number::TryFormatInt32",
    "System.Number::<TryFormatInt32>g__TryFormatInt32Slow|22_0",
    "System.Number::Int32ToNumber",
    "System.Number::NumberToStringFormat",
    "System.Number::RoundNumber",
    "System.Number::FindSection",
    "System.Number::WriteDigits",
    "System.Number::WriteTwoDigits",
    "System.Number::WriteFourDigits",
    "System.Number::UInt32ToDecChars",
    "System.Collections.Generic.ValueListBuilder`1::Grow",
    "System.Collections.Generic.ValueListBuilder`1::Dispose",
    "System.Text.Rune::EncodeToUtf8",
    "System.Text.Rune::TryEncodeToUtf8",
    "System.Text.UTF8Encoding::GetByteCount",
    "System.Text.UTF8Encoding::GetBytes",
    "System.Text.UTF8Encoding+UTF8EncodingSealed::GetBytes",
    "System.Globalization.DateTimeFormatInfo::GetInstance",
    "System.Globalization.DateTimeFormatInfo::get_DateTimeOffsetPattern",
    "System.Globalization.DateTimeFormatInfo::get_FullDateTimePattern",
    "System.Globalization.DateTimeFormatInfo::get_GeneralShortTimePattern",
    "System.Globalization.DateTimeFormatInfo::get_GeneralLongTimePattern",
    "System.Globalization.DateTimeFormatInfo::DateSeparatorTChar",
    "System.Globalization.DateTimeFormatInfo::TimeSeparatorTChar",
    "System.Globalization.DateTimeFormatInfo::AMDesignatorTChar",
    "System.Globalization.DateTimeFormatInfo::PMDesignatorTChar",
    "System.ThrowHelper::ThrowArgumentOutOfRange_Range",
    "System.SR::get_ArgumentOutOfRange_Range",
    "System.SR::get_Format_BadQuote",
    "System.SR::get_Format_InvalidString",
})

# Genuine VM/runtime/SIMD/resource/exception service boundaries only.
ALLOWED_FORMAT_SERVICES = frozenset({
    "060005E0",  # GC::KeepAlive
    "060006EB",  # Object::GetType
    "060006EC",  # Object::MemberwiseClone
    "06000965",  # String::FastAllocateString(MethodTable*, IntPtr)
    "060009AE",  # String::.ctor(ReadOnlySpan<Char>)
    "06001310",  # FormatException::.ctor(String)
    "06001EAB",  # SpanHelpers::Memmove
    "06001F56",  # SR::GetResourceString
    "06001F57",  # SR::Format(String, Object)
    "06001F58",  # SR::Format(String, Object, Object)
    "06003A16",  # SharedArrayPool`1::Rent
    "06003A17",  # SharedArrayPool`1::Return
    "06004C31",  # Utf16Utility::GetPointerToFirstInvalidChar
    "06004C78",  # Utf8Utility::TranscodeToUtf8
    "06006C15",  # X86Base::get_IsSupported
    "06007833",  # Lzcnt::get_IsSupported
    "06007BA9",  # MemoryMarshal::GetArrayDataReference
    "0600812F",  # RuntimeHelpers::CreateSpan
    "06008134",  # RuntimeHelpers::IsReferenceOrContainsReferences
    "0600835F",  # Unsafe::AsPointer
    "06008362",  # Unsafe::As
    "06008363",  # Unsafe::Add(ref T, int)
    "06008364",  # Unsafe::Add(ref T, nint)
    "06008366",  # Unsafe::Add(ref T, nuint)
    "06008368",  # Unsafe::AreSame
    "06008369",  # Unsafe::BitCast
    "0600836F",  # Unsafe::CopyBlockUnaligned
    "06008380",  # Unsafe::AsRef
})

# Additional intrinsic/exception services used by already-migrated NY20 CoreLib helpers
# (UnixTime ArgumentOutOfRangeException, String::op_Equality, Span::Slice, etc.).
ALLOWED_OTHER_SERVICES = ALLOWED_FORMAT_SERVICES | frozenset({
    "0600062E",  # Math::ModF (InternalCall used by NY20 TimeSpan::FromUnits)
    "06000CA0",  # ArgumentOutOfRangeException::.ctor(String, String)
    "06000CA2",  # ArgumentOutOfRangeException::.ctor(String, Object, String)
    "06004F37",  # Vector128::get_IsHardwareAccelerated
    "06008367",  # Unsafe::AddByteOffset
    "06008379",  # Unsafe::ReadUnaligned
})


def require(cond, message):
    if not cond:
        raise AssertionError(message)


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def find_csc_and_refs(dotnet_root: Path):
    sdks = sorted((dotnet_root / "sdk").glob("10.*"))
    require(sdks, "missing .NET 10 SDK")
    csc = sdks[-1] / "Roslyn" / "bincore" / "csc.dll"
    require(csc.exists(), f"missing csc.dll at {csc}")
    packs = sorted((dotnet_root / "packs" / "Microsoft.NETCore.App.Ref").glob("10.*"))
    require(packs, "missing .NET 10 ref pack")
    refs = packs[-1] / "ref" / "net10.0"
    require((refs / "System.Runtime.dll").exists(), f"missing ref pack at {refs}")
    return csc, refs


def build_and_oracle(out: Path, source: Path, runtime: Path):
    dotnet_exe = shutil.which("dotnet")
    require(dotnet_exe, "dotnet executable not found")
    dotnet_root = runtime.parents[2]
    csc, refs = find_csc_and_refs(dotnet_root)

    caller = out / "DateTimeOffsetFormat.dll"
    cmd = [
        dotnet_exe, str(csc), "/nologo", "/target:library", "/optimize+", "/langversion:14",
        f"/out:{caller}",
        f"/r:{refs / 'System.Runtime.dll'}",
        f"/r:{refs / 'System.Memory.dll'}",
        str(source),
    ]
    p = subprocess.run(cmd, capture_output=True, text=True)
    require(p.returncode == 0, f"csc DateTimeOffsetFormat.cs failed:\n{p.stdout}\n{p.stderr}")

    oracle_cs = out / "Oracle.cs"
    oracle_cs.write_text(
        "using System;\n"
        "using System.Globalization;\n"
        "using System.Reflection;\n"
        "class Oracle {\n"
        "  static void Main(string[] args) {\n"
        "    CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;\n"
        "    CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;\n"
        "    var t = typeof(DateTimeOffsetFormat);\n"
        "    int[] xs = { 0, 1, -1, int.MinValue, int.MaxValue };\n"
        "    foreach (var name in args) {\n"
        "      var m = t.GetMethod(name, BindingFlags.Public | BindingFlags.Static);\n"
        "      Console.Write(\"DateTimeOffsetFormat\\t\" + name);\n"
        "      foreach (int x in xs) Console.Write(\"\\t\" + (int)m.Invoke(null, new object[] { x }));\n"
        "      Console.WriteLine();\n"
        "    }\n"
        "  }\n"
        "}\n",
        encoding="utf-8",
    )
    oracle_dll = out / "Oracle.dll"
    p = subprocess.run(
        [
            dotnet_exe, str(csc), "/nologo", "/optimize+",
            f"/out:{oracle_dll}",
            f"/r:{refs / 'System.Runtime.dll'}",
            f"/r:{refs / 'System.Console.dll'}",
            f"/r:{caller}",
            str(oracle_cs),
        ],
        capture_output=True, text=True,
    )
    require(p.returncode == 0, f"csc Oracle.cs failed:\n{p.stdout}\n{p.stderr}")
    (out / "Oracle.runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}',
        encoding="utf-8",
    )
    p = subprocess.run(
        [dotnet_exe, "exec", "--fx-version", "10.0.14", str(oracle_dll), *NAMES],
        capture_output=True, text=True,
    )
    require(p.returncode == 0, f"oracle failed:\n{p.stdout}\n{p.stderr}")
    oracle = {}
    for line in p.stdout.splitlines():
        if not line.strip():
            continue
        cols = line.split("\t")
        require(len(cols) == 7 and cols[0] == "DateTimeOffsetFormat", f"bad oracle line: {line}")
        oracle[cols[1]] = [int(v) for v in cols[2:]]
    require(set(oracle) == set(NAMES), "incomplete oracle")
    return caller, oracle


def run_dual(hosts: Path, deps, out: Path, caller: Path, label: str, names, oracle):
    cases = out / f"{label}.tsv"
    cases.write_text(
        "".join(f"DateTimeOffsetFormat\t{n}\t" + "\t".join(map(str, oracle[n])) + "\n" for n in names),
        encoding="ascii",
    )
    dispatch = out / f"{label}.dispatch.tsv"
    managed = out / f"{label}.managed.tsv"
    dep_args = []
    for d in deps:
        dep_args.extend(["--load", str(d)])

    results = []
    for host in ("priority_plain", "bcl_audit_host"):
        extra = [str(dispatch), str(managed)] if host == "bcl_audit_host" else []
        proc = subprocess.run(
            [str(hosts / f"{host}.exe"), *dep_args, str(caller), str(cases), *extra],
            capture_output=True, timeout=240,
        )
        log = proc.stdout + proc.stderr
        (out / f"{label}.{host}.log").write_bytes(log)
        results.append((proc.returncode, log))
    require(results[0] == results[1], f"{label}: priority_plain and bcl_audit_host logs differ")
    status, raw = results[0]
    log = raw.decode("utf-8")
    require("sentinel overwritten" not in log and f"methods={len(names)} rows={len(names) * 5} " in log,
            f"{label}: incomplete replay or sentinel overwrite")
    actual = {(n, x): (v, 0) for n in names for x, v in zip(INPUTS, oracle[n])}
    failures = set()
    for method, x, wanted, got, code in re.findall(
        r"DateTimeOffsetFormat::(\w+) input=(-?\d+) expected=(-?\d+) actual=(-?\d+) status=(\d+)", log
    ):
        key = (method, int(x))
        require(key not in failures and actual[key] == (int(wanted), 0), f"{label}: unexpected row {key}")
        failures.add(key)
        actual[key] = (int(got), int(code))
    passed = [n for n in names if not any((n, x) in failures for x in INPUTS)]
    require(status == int(bool(failures)) and re.findall(r"PASS DateTimeOffsetFormat::(\w+) 5", log) == passed,
            f"{label}: host exit/pass counters mismatch")
    trows = [l.split("\t") for l in dispatch.read_text(encoding="utf-8").splitlines() if l.strip()]
    mrows = [l.split("\t") for l in managed.read_text(encoding="utf-8").splitlines() if l.strip()]
    return actual, failures, trows, mrows, dispatch.read_bytes(), managed.read_bytes()


def audit_traces(trows, mrows, client_sha: str, core: Image):
    virtual_calls = set()
    for r in mrows:
        if len(r) == 9 and r[4].startswith("06") and r[4] != r[6] and r[1] == r[5] == CORE_SHA:
            require(r[8] in ("enter", "return", "unwind"), f"service cannot override local 06 slot: {r}")
            parent_m = core.method(r[2])
            il = int(r[3][3:], 16)
            opcode = parent_m.code[il]
            require(opcode in (0x28, 0x6F), f"non-call virtual site {r[2]} {r[3]} op=0x{opcode:02X}")
            virtual_calls.add(tuple(r[1:8]))

    frames = list(parse_events(mrows, virtual_calls=virtual_calls))
    require(frames, "no managed frames recorded")

    outcomes = Counter()
    root_tokens = Counter()
    entered_names = Counter()
    service_tokens = Counter()
    throws = 0
    for frame in frames:
        entry, src, caller, site, operand, target, token, label = frame.row
        require(src == client_sha and target == CORE_SHA, f"unexpected root image: {frame.row}")
        if token in EXPECTED_ROOT_TOKENS:
            root_tokens[token] += 1
        for ev in frame.events():
            outcomes[ev.event] += 1
            _, esrc, eparent, eloc, eop, etgt, etok, ename = ev.row
            if ev.event == "enter":
                entered_names[ename] += 1
            elif ev.event == "throw":
                require(esrc == CORE_SHA, f"throw outside CoreLib: {ev}")
                il = int(eloc[3:], 16)
                require(core.method(eparent).code[il] == 0x7A, f"throw not at 0x7A: {ev}")
                throws += 1
            elif ev.event == "service":
                require(etgt == CORE_SHA, f"service outside CoreLib: {ev}")
                allowed = ALLOWED_FORMAT_SERVICES if token in EXPECTED_FORMAT_ROOTS else ALLOWED_OTHER_SERVICES
                require(etok in allowed, f"disallowed service {etok} {ename}")
                service_tokens[etok] += 1

    require(outcomes["enter"] == outcomes["return"] + outcomes["unwind"],
            f"unbalanced events: {dict(outcomes)}")
    require(set(root_tokens) == EXPECTED_ROOT_TOKENS,
            f"missing DateTimeOffset root tokens: {sorted(EXPECTED_ROOT_TOKENS - set(root_tokens))}")
    missing_milestones = REQUIRED_MILESTONES - set(entered_names)
    require(not missing_milestones, f"missing CoreLib IL milestones: {sorted(missing_milestones)}")
    require(throws >= 40, f"expected >=40 real CoreLib 0x7A throws, got {throws}")

    legacy_forbidden = [r for r in trows if len(r) > 3 and r[2] == "100D9" and r[3] in FORBIDDEN_LEGACY_OPS]
    require(not legacy_forbidden,
            f"unexpected legacy 100D9 formatting/UnixTime fallback rows: {len(legacy_forbidden)} sample={legacy_forbidden[:3]}")
    return frames, outcomes, root_tokens, entered_names, service_tokens, throws


def verify_negative_controls(trows, mrows, client_sha: str, core: Image):
    # Control 1: forged legacy 100D9 Op::Format (0000002B) row must be caught.
    forged_t = list(trows) + [[
        "DateTimeOffsetFormat::StandardStrings", "IL_0009", "100D9", "0000002B",
        "DateTimeOffsetFormat::StandardStrings", "06000005",
    ]]
    caught = 0
    try:
        audit_traces(forged_t, mrows, client_sha, core)
    except AssertionError as e:
        require("100D9" in str(e), f"unexpected control1 error: {e}")
        caught += 1

    # Control 2: forged formatting service event inside a real DateTimeOffset::ToString frame must be caught.
    forged_s = list(mrows)
    idx = next(i for i, r in enumerate(forged_s) if len(r) == 9 and r[8] == "enter" and r[6] == "060011AF")
    forged_s.insert(idx + 1, [
        forged_s[idx][0], CORE_SHA, "060011AF", "IL_000E",
        "2B000295", CORE_SHA, "06001399", "System.DateTimeFormat::TryFormatO", "service",
    ])
    try:
        audit_traces(trows, forged_s, client_sha, core)
    except AssertionError as e:
        require("disallowed service 06001399" in str(e), f"unexpected control2 error: {e}")
        caught += 1

    # Control 3: dropped return/unwind event breaks call-tree balance and must be caught.
    forged_b = [r for r in mrows[:-1]]
    try:
        audit_traces(trows, forged_b, client_sha, core)
    except (AssertionError, ValueError):
        caught += 1

    require(caught == 3, f"expected 3/3 negative trace controls caught, got {caught}")
    print("PASS negative_controls=3/3")


def tamper_variants(core: Image, data: bytes):
    def il_offset(rid: int):
        m = core.method(f"06{rid:06X}")
        start = core.offset(m.rva)
        start += 1 if (data[start] & 3) == 2 else 4 * (core.u16(start) >> 12)
        require(data[start:start + len(m.code)] == m.code, f"unexpected body for 06{rid:06X}")
        return start

    # 1. Alter an IL byte inside DateTimeFormat::TryFormatO (06001399).
    at1 = il_offset(0x1399)
    b1 = bytes([data[at1] ^ 0x01])
    yield "tampered-tryformat-o", "RoundTripRfcSortableUniversal", data[:at1] + b1 + data[at1 + 1:]

    # 2. Alter an IL byte inside DateTimeFormat::FormatCustomizedTimeZone (0600138A).
    at2 = il_offset(0x138A)
    b2 = bytes([data[at2] ^ 0x01])
    yield "tampered-timezone-format", "OffsetsAndFractions", data[:at2] + b2 + data[at2 + 1:]

    # 3. Alter MethodDef flags on DateTimeOffset::ToString() (060011AC).
    tstart, tsize, _ = core.tables[6]
    row_at = tstart + (0x11AC - 1) * tsize + 6
    b3 = bytes([data[row_at] ^ 0x05])
    yield "tampered-tostring-flags", "StandardStrings", data[:row_at] + b3 + data[row_at + 1:]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--hosts", type=Path, required=True)
    ap.add_argument("--runtime", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--source", type=Path, default=Path(__file__).with_name("DateTimeOffsetFormat.cs"))
    ap.add_argument("--baseline", type=Path)
    ap.add_argument("--recovery", type=Path)
    args = ap.parse_args()

    require(not args.out.exists(), f"output directory already exists: {args.out}")
    args.out.mkdir(parents=True)

    rt = args.runtime / "System.Runtime.dll"
    core_path = args.runtime / "System.Private.CoreLib.dll"
    require(sha256(rt) == RUNTIME_SHA, "System.Runtime.dll SHA-256 mismatch")
    require(sha256(core_path) == CORE_SHA, "System.Private.CoreLib.dll SHA-256 mismatch")

    caller, oracle = build_and_oracle(args.out, args.source, args.runtime)
    client_sha = sha256(caller)
    print(f"DateTimeOffsetFormat.dll sha256={client_sha} methods={len(NAMES)} rows={len(NAMES) * 5}")

    with closing(Image(core_path, CORE_SHA)) as core:
        if args.baseline:
            _, bfail, btrows, bmrows, _, _ = run_dual(
                args.baseline, [rt, core_path], args.out, caller, "baseline", NAMES, oracle
            )
            b_fmt_100d9 = sum(1 for r in btrows if len(r) > 3 and r[2] == "100D9" and r[3] in ("0000002B", "0000003F"))
            b_fmt_roots = sum(1 for r in bmrows if len(r) == 9 and r[8] == "enter" and r[6] in EXPECTED_FORMAT_ROOTS)
            b_unix_roots = sum(1 for r in bmrows if len(r) == 9 and r[8] == "enter" and r[6] in EXPECTED_UNIX_ROOTS)
            require(len(bfail) > 0 and b_fmt_100d9 > 0 and b_fmt_roots == 0,
                    f"unexpected baseline: fails={len(bfail)} fmt_100D9={b_fmt_100d9} fmt_roots={b_fmt_roots}")
            print(f"PASS baseline_repro fails={len(bfail)} fmt_100D9={b_fmt_100d9} fmt_roots={b_fmt_roots} unix_roots={b_unix_roots}")

        # 1. Positive forward & reverse dual-host runs.
        _, ffail, ftrows, fmrows, fdisp_b, fman_b = run_dual(
            args.hosts, [rt, core_path], args.out, caller, "forward", NAMES, oracle
        )
        require(not ffail, f"forward failures: {ffail}")
        _, rfail, _, _, rdisp_b, rman_b = run_dual(
            args.hosts, [core_path, rt], args.out, caller, "reverse", NAMES, oracle
        )
        require(not rfail, f"reverse failures: {rfail}")
        require(fdisp_b == rdisp_b and fman_b == rman_b, "forward and reverse traces differ")

        frames, outcomes, root_tokens, entered_names, service_tokens, throws = audit_traces(
            ftrows, fmrows, client_sha, core
        )
        fmt_roots = sum(v for k, v in root_tokens.items() if k in EXPECTED_FORMAT_ROOTS)
        unix_roots = sum(v for k, v in root_tokens.items() if k in EXPECTED_UNIX_ROOTS)
        print(
            f"PASS positive fwd==rev methods={len(NAMES)} rows={len(NAMES) * 5} "
            f"roots={len(frames)} dto_fmt_roots={fmt_roots} dto_unix_roots={unix_roots} "
            f"distinct_il={len(entered_names)} enters={outcomes['enter']} "
            f"returns={outcomes['return']} unwinds={outcomes['unwind']} "
            f"throws={throws} services={outcomes['service']} legacy_fmt_unix_100D9=0"
        )
        verify_negative_controls(ftrows, fmrows, client_sha, core)

        # 2. Bare-load (deps=[]) preservation check.
        _, bare_fail, bare_t, bare_m, _, _ = run_dual(
            args.hosts, [], args.out, caller, "bare", BARE_NAMES, oracle
        )
        bare_fmt_100d9 = sum(1 for r in bare_t if len(r) > 3 and r[2] == "100D9" and r[3] in FORBIDDEN_LEGACY_OPS)
        require(not bare_fail and not bare_m and bare_fmt_100d9 > 0,
                f"bare-load fallback broken: fails={bare_fail} mrows={len(bare_m)} legacy_ops={bare_fmt_100d9}")
        print(f"PASS bare_load methods={len(BARE_NAMES)} rows={len(BARE_NAMES) * 5} managed=0 legacy_ops={bare_fmt_100d9}")

        # 3. Refusal matrix (missing core, missing runtime, duplicate core, tampered CoreLib variants).
        def check_refusal(label, deps, names):
            actual, failures, trows, mrows, _, _ = run_dual(
                args.hosts, deps, args.out, caller, label, names, oracle
            )
            require(len(failures) == len(names) * 5 and all(code == 5 for _, code in actual.values()),
                    f"{label}: expected all status=5, got {actual}")
            require(not trows and not mrows, f"{label}: expected 0 trace/managed rows before refusal")
            print(f"PASS refusal {label} refused={len(failures)}/{len(names) * 5} status=5 pre_exec=0")

        check_refusal("missing-core", [rt], FORMAT_NAMES + ("UnixTimeConversions",))
        check_refusal("missing-runtime", [core_path], FORMAT_NAMES)
        check_refusal("duplicate-core", [rt, core_path, core_path], ("StandardStrings", "TryFormatUtf8", "UnixTimeConversions"))

        tampered_path = args.out / "tampered-core.dll"
        core_bytes = core_path.read_bytes()
        saved_tampered = None
        for label, method, data in tamper_variants(core, core_bytes):
            tampered_path.write_bytes(data)
            check_refusal(label, [rt, tampered_path], (method,))
            if saved_tampered is None:
                saved_tampered = data

        # 4. C11 public-ABI same-context recovery & stale handle probe (if provided).
        if args.recovery:
            tampered_path.write_bytes(saved_tampered)
            p = subprocess.run(
                [
                    str(args.recovery), str(caller), str(rt), str(core_path), str(tampered_path),
                    str(oracle["StandardStrings"][0]),
                    str(oracle["OffsetsAndFractions"][0]),
                    str(oracle["TryFormatUtf8"][0]),
                    str(oracle["CustomProviders"][0]),
                    str(oracle["UnixTimeConversions"][0]),
                    str(oracle["InvalidFormatsAndUnixBounds"][0]),
                ],
                capture_output=True, text=True,
            )
            require(p.returncode == 0, f"recovery probe failed:\n{p.stdout}\n{p.stderr}")
            print(p.stdout.strip())
        tampered_path.unlink(missing_ok=True)

    print("ALL DATE_TIME_OFFSET_FORMAT CHECKS PASSED")


if __name__ == "__main__":
    main()
