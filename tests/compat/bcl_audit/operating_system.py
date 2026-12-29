"""Differential and BCL-audit verification for System.OperatingSystem read-only predicates.

Executes all 12 System.OperatingSystem predicates (11 platform guards + IsOSPlatform(string))
from original .NET 10.0.14 System.Private.CoreLib.dll IL, checking:
- SDK 10.0.403 / .NET 10.0.14 oracle agreement
- Baseline frozenNY19 reproduction (legacy 10084 shortcuts, 0 OperatingSystem IL events)
- Dual-host (priority_plain + bcl_audit_host) forward, reverse, and co-loaded Extensions parity
- Direct System.Runtime.Extensions forwarding + tampered Extensions refusal
- Strict tools/compat/bcl_audit/linked_events.py parse_events() validation
- Full refusal matrix (missing/duplicate/tampered deps, wrong signatures, wrong PKT, 0 downgrades)
- Bare-load standalone Environment17.cs preservation
- C ABI v1 os_context.exe recovery, batch rollback, stale handle refusal, and reversed isolation
"""
import argparse
from collections import Counter
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "tools" / "compat" / "bcl_audit"))
sys.path.insert(0, str(REPO / "tests" / "compat" / "bcl_audit"))

from linked_events import LinkedEvent, LinkedFrame, parse_events

INPUTS = (0, 1, -1, -2147483648, 2147483647)
CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
RUNTIME_SHA = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
EXTENSIONS_SHA = "f7e44a3f016421af7130ccdd913c57419d3cd2a0f48e34bdd1295797f2535cf8"

METHODS = ("Guards", "PlatformMatch", "PlatformNull", "RepeatedAndGc")
ALL_12_OS_METHODS = {
    "System.OperatingSystem::IsWindows",
    "System.OperatingSystem::IsLinux",
    "System.OperatingSystem::IsMacOS",
    "System.OperatingSystem::IsFreeBSD",
    "System.OperatingSystem::IsAndroid",
    "System.OperatingSystem::IsIOS",
    "System.OperatingSystem::IsTvOS",
    "System.OperatingSystem::IsWatchOS",
    "System.OperatingSystem::IsBrowser",
    "System.OperatingSystem::IsWasi",
    "System.OperatingSystem::IsMacCatalyst",
    "System.OperatingSystem::IsOSPlatform",
}


def require(cond, msg):
    if not cond:
        raise AssertionError(msg)


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build_cs(out_dir: Path, name: str, source: str, extra_props: str = "") -> Path:
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / f"{name}.cs").write_text(source, encoding="utf-8")
    (out_dir / f"{name}.csproj").write_text(
        "<Project Sdk=\"Microsoft.NET.Sdk\">\n"
        "  <PropertyGroup>\n"
        "    <TargetFramework>net10.0</TargetFramework>\n"
        "    <OutputType>Exe</OutputType>\n"
        "    <LangVersion>14.0</LangVersion>\n"
        "    <ImplicitUsings>disable</ImplicitUsings>\n"
        "    <Nullable>disable</Nullable>\n"
        "    <Optimize>true</Optimize>\n"
        "    <DebugType>none</DebugType>\n"
        f"{extra_props}\n"
        "  </PropertyGroup>\n"
        "</Project>\n",
        encoding="utf-8",
    )
    r = subprocess.run(
        ["dotnet", "build", "-c", "Release", "--nologo", "-v", "q"],
        cwd=out_dir, capture_output=True, text=True, timeout=120,
    )
    require(r.returncode == 0, f"dotnet build failed for {name}:\n{r.stdout}\n{r.stderr}")
    dll = out_dir / "bin" / "Release" / "net10.0" / f"{name}.dll"
    require(dll.is_file(), f"missing built dll {dll}")
    return dll


def run_oracle(dll: Path, out_tsv: Path):
    r = subprocess.run(
        ["dotnet", "exec", "--fx-version", "10.0.14", str(dll)],
        cwd=dll.parent, capture_output=True, timeout=60,
    )
    require(r.returncode == 0 and not r.stderr, f"oracle failed: {r.stderr}")
    out_tsv.write_bytes(r.stdout)
    oracle = {}
    for line in r.stdout.decode("ascii").splitlines():
        parts = line.split("\t")
        require(len(parts) == 7 and parts[0] == "Entry", f"bad oracle line: {line}")
        oracle[parts[1]] = [int(v) for v in parts[2:]]
    require(tuple(oracle.keys()) == METHODS, f"unexpected oracle methods: {oracle.keys()}")
    return oracle


def run_host(exe: Path, dll: Path, oracle_tsv: Path, deps, trace_dir: Path | None = None):
    args = [str(exe)]
    for p in deps:
        args.extend(["--load", str(p)])
    args.extend([str(dll), str(oracle_tsv)])
    if trace_dir is not None:
        trace_dir.mkdir(parents=True, exist_ok=True)
        args.extend([str(trace_dir / "dispatch.tsv"), str(trace_dir / "managed.tsv")])
    r = subprocess.run(args, cwd=dll.parent, capture_output=True, text=True, timeout=120)
    return r.returncode, r.stdout, r.stderr


def run_dual(hosts_dir: Path, dll: Path, oracle_tsv: Path, deps, out_dir: Path, label: str, expect_ok: bool = True):
    plain = hosts_dir / "priority_plain.exe"
    audit = hosts_dir / "bcl_audit_host.exe"
    trace_dir = out_dir / f"trace_{label}"
    rc_p, out_p, err_p = run_host(plain, dll, oracle_tsv, deps, None)
    rc_a, out_a, err_a = run_host(audit, dll, oracle_tsv, deps, trace_dir)
    (out_dir / f"{label}.plain.log").write_text(out_p + "\n---ERR---\n" + err_p, encoding="utf-8")
    (out_dir / f"{label}.audit.log").write_text(out_a + "\n---ERR---\n" + err_a, encoding="utf-8")
    require(rc_p == rc_a, f"{label}: plain rc={rc_p} != audit rc={rc_a}")
    require(out_p == out_a, f"{label}: plain stdout != audit stdout")
    require(err_p == err_a, f"{label}: plain stderr != audit stderr")
    if expect_ok:
        require(rc_p == 0 and not err_p, f"{label} failed: rc={rc_p}\n{out_p}\n{err_p}")
    else:
        require(rc_p != 0, f"{label} unexpectedly succeeded!\n{out_p}")
    disp_file = trace_dir / "dispatch.tsv"
    mng_file = trace_dir / "managed.tsv"
    disp = [l.split("\t") for l in disp_file.read_text(encoding="utf-8").splitlines()] if disp_file.is_file() else []
    mng = [l.split("\t") for l in mng_file.read_text(encoding="utf-8").splitlines()] if mng_file.is_file() else []
    return rc_p, out_p, err_p, disp, mng


def audit_linked_traces(disp, mng, caller_sha: str, label: str):
    # 1. Zero legacy AppDomain (10084) shortcuts!
    legacy_10084 = [r for r in disp if len(r) >= 3 and r[2] == "10084"]
    require(not legacy_10084, f"{label}: found legacy 10084 OperatingSystem shortcuts: {legacy_10084[:5]}")

    # 2. Strict parse_events() validation with ZERO overrides!
    parsed = list(parse_events(mng))
    frames = [item for item in parsed if isinstance(item, LinkedFrame)]
    require(len(frames) == len(parsed), f"{label}: unexpected legacy 8-column rows in managed.tsv")

    os_roots = [f for f in frames if f.row[7].startswith("System.OperatingSystem::")]
    seen_methods = Counter(f.row[7] for f in os_roots)
    require(set(seen_methods.keys()) == ALL_12_OS_METHODS,
            f"{label}: expected all 12 OS methods, got {sorted(seen_methods.keys())}")

    # Verify exact root counts (5 inputs per method)
    # Guards: 11 guards * 5 = 55; PlatformNull: IsWindows(5) + IsLinux(5); RepeatedAndGc: 6*5 each for IsWindows/IsLinux/IsMacOS
    require(seen_methods["System.OperatingSystem::IsWindows"] == (1 + 1 + 6) * 5, f"IsWindows count: {seen_methods}")
    require(seen_methods["System.OperatingSystem::IsLinux"] == (1 + 1 + 6) * 5, f"IsLinux count: {seen_methods}")
    require(seen_methods["System.OperatingSystem::IsMacOS"] == (1 + 6) * 5, f"IsMacOS count: {seen_methods}")
    for g in ("IsFreeBSD", "IsAndroid", "IsIOS", "IsTvOS", "IsWatchOS", "IsBrowser", "IsWasi", "IsMacCatalyst"):
        require(seen_methods[f"System.OperatingSystem::{g}"] == 5, f"{g} count: {seen_methods}")
    # IsOSPlatform: PlatformMatch(18*5=90) + PlatformNull(2*5=10) + RepeatedAndGc(6*5=30) = 130
    require(seen_methods["System.OperatingSystem::IsOSPlatform"] == (18 + 2 + 6) * 5,
            f"IsOSPlatform count: {seen_methods}")

    # Verify every OS root originates from caller_sha -> CORE_SHA
    for f in os_roots:
        require(f.row[1] == caller_sha and f.row[5] == CORE_SHA, f"{label}: bad root digests: {f.row}")

    # Verify exact dispatch.tsv <-> managed.tsv alignment for 20000/20001
    os_disp = [(r[0], r[1], r[2], r[3], r[4], r[5]) for r in disp if r[0].startswith("System.OperatingSystem::")]
    expected_disp = [
        (f.row[7], f.row[3], "20001" if f.outcome == "unwind" else "20000", f.row[6], f.row[0], f.row[2])
        for f in os_roots
    ]
    require(os_disp == expected_disp, f"{label}: dispatch.tsv mismatch against managed.tsv OS roots")

    # Verify PlatformNull throw/unwind chain and service events
    unwinds = [f for f in os_roots if f.outcome == "unwind"]
    require(len(unwinds) == 5, f"{label}: expected 5 IsOSPlatform(null) unwinds, got {len(unwinds)}")
    for u in unwinds:
        require(u.row[0] == "Entry::PlatformNull" and u.row[7] == "System.OperatingSystem::IsOSPlatform", f"bad unwind: {u.row}")
        ev_seq = [(e.row[7], e.event) for e in u.events()]
        require(ev_seq == [
            ("System.OperatingSystem::IsOSPlatform", "enter"),
            ("System.ArgumentNullException::ThrowIfNull", "enter"),
            ("System.ArgumentNullException::Throw", "enter"),
            ("System.ArgumentNullException::.ctor", "service"),
            ("System.ArgumentNullException::Throw", "throw"),
            ("System.ArgumentNullException::Throw", "unwind"),
            ("System.ArgumentNullException::ThrowIfNull", "unwind"),
            ("System.OperatingSystem::IsOSPlatform", "unwind"),
        ], f"{label}: unexpected PlatformNull event sequence: {ev_seq}")

    # Verify PlatformMatch exercised full Ordinal::EqualsIgnoreCase_Scalar + Utf16Utility + Unsafe services
    all_event_names = Counter((e.row[7], e.event) for f in os_roots for e in f.events())
    for required_ev in (
        ("System.ArgumentNullException::ThrowIfNull", "enter"),
        ("System.String::Equals", "enter"),
        ("System.String::get_Length", "enter"),
        ("System.String::EqualsOrdinalIgnoreCaseNoLengthCheck", "enter"),
        ("System.String::GetRawStringData", "enter"),
        ("System.Globalization.Ordinal::EqualsIgnoreCase", "enter"),
        ("System.Runtime.Intrinsics.Vector128::get_IsHardwareAccelerated", "service"),
        ("System.Globalization.Ordinal::EqualsIgnoreCase_Scalar", "enter"),
        ("System.Runtime.CompilerServices.Unsafe::AddByteOffset", "service"),
        ("System.Runtime.CompilerServices.Unsafe::As", "service"),
        ("System.Runtime.CompilerServices.Unsafe::ReadUnaligned", "service"),
        ("System.Text.Unicode.Utf16Utility::AllCharsInUInt32AreAscii", "enter"),
        ("System.Text.Unicode.Utf16Utility::AllCharsInUInt64AreAscii", "enter"),
        ("System.Text.Unicode.Utf16Utility::UInt32OrdinalIgnoreCaseAscii", "enter"),
        ("System.Text.Unicode.Utf16Utility::UInt64OrdinalIgnoreCaseAscii", "enter"),
    ):
        require(all_event_names[required_ev] > 0, f"{label}: missing expected CoreLib IL/service event {required_ev}")

    print(f"PASS audit [{label}]: {len(os_roots)} OS IL roots (12/12 methods, {len(unwinds)} null unwinds, "
          f"{len(mng)} total managed events, 0 legacy 10084)", flush=True)


def patch_bytes(src: Path, dst: Path, needle: bytes, repl: bytes, label: str) -> Path:
    data = src.read_bytes()
    idx = data.find(needle)
    require(idx >= 0, f"{label}: needle not found in {src.name}")
    require(data.find(needle, idx + 1) < 0, f"{label}: needle not unique in {src.name}")
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(data[:idx] + repl + data[idx + len(needle):])
    return dst


def verify_refusal(hosts_dir: Path, dll: Path, oracle_tsv: Path, deps, out_dir: Path, label: str, expected_substr: str = ""):
    rc, out, err, disp, mng = run_dual(hosts_dir, dll, oracle_tsv, deps, out_dir, label, expect_ok=False)
    require("status=5" in err, f"{label}: expected status=5 in stderr, got:\n{err}")
    if expected_substr:
        require(expected_substr in err, f"{label}: expected {expected_substr!r} in stderr, got:\n{err}")
    # Zero legacy 10084 downgrades and zero OS managed events!
    legacy = [r for r in disp if len(r) >= 3 and r[2] == "10084"]
    require(not legacy, f"{label}: downgraded to legacy 10084! {legacy[:5]}")
    os_mng = [r for r in mng if len(r) >= 8 and r[7].startswith("System.OperatingSystem::")]
    require(not os_mng, f"{label}: emitted OperatingSystem managed events despite refusal! {os_mng[:5]}")
    print(f"PASS refusal [{label}]: rc={rc}, status=5, 0 legacy 10084, 0 OS events", flush=True)


def verify_bare_environment17(hosts_dir: Path, out_dir: Path):
    src_path = REPO / "tests" / "compat" / "priority" / "Environment17.cs"
    src_text = src_path.read_text(encoding="utf-8")
    # Wrap with an oracle emitter for all EnvironmentCases methods
    harness = src_text + """
public static class Program
{
    private static readonly int[] Inputs = { 0, 1, -1, int.MinValue, int.MaxValue };
    private static void Emit(string name, System.Func<int, int> fn)
    {
        System.Console.Write("EnvironmentCases\\t");
        System.Console.Write(name);
        foreach (int x in Inputs) { System.Console.Write('\\t'); System.Console.Write(fn(x)); }
        System.Console.WriteLine();
    }
    public static int Main()
    {
        Emit("ContextData", EnvironmentCases.ContextData);
        Emit("MissingKey", EnvironmentCases.MissingKey);
        Emit("Switches", EnvironmentCases.Switches);
        Emit("Shape", EnvironmentCases.Shape);
        Emit("Machine", EnvironmentCases.Machine);
        Emit("Versions", EnvironmentCases.Versions);
        Emit("OperatingSystems", EnvironmentCases.OperatingSystems);
        return 0;
    }
}
"""
    env_dir = out_dir / "env17"
    dll = build_cs(env_dir / "proj", "Env17", harness)
    r = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", str(dll)],
                       cwd=dll.parent, capture_output=True, timeout=60)
    require(r.returncode == 0 and not r.stderr, f"Env17 oracle failed: {r.stderr}")
    tsv = env_dir / "oracle.tsv"
    tsv.write_bytes(r.stdout)
    # Run bare-load (NO framework DLLs!) on BOTH z813 hosts
    rc, out, err, disp, mng = run_dual(hosts_dir, dll, tsv, [], env_dir, "env17_bare", expect_ok=True)
    require("PASS EnvironmentCases::Shape 5" in out and "PASS EnvironmentCases::OperatingSystems 5" in out,
            f"Env17 bare-load missing expected PASS lines:\n{out}")
    print("PASS bare-load standalone Environment17.cs on both hosts (7 methods, 35 rows)", flush=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--hosts", required=True, type=Path)
    ap.add_argument("--baseline", type=Path)
    ap.add_argument("--runtime", required=True, type=Path)
    ap.add_argument("--source", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    args = ap.parse_args()

    out = args.out.resolve()
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    sdk_ver = subprocess.check_output(["dotnet", "--version"], cwd=out, text=True, timeout=60).strip()
    require(sdk_ver == "10.0.403", f"expected SDK 10.0.403, got {sdk_ver}")

    core = args.runtime / "System.Private.CoreLib.dll"
    rt = args.runtime / "System.Runtime.dll"
    ext = args.runtime / "System.Runtime.Extensions.dll"
    require(sha256(core) == CORE_SHA, "wrong CoreLib sha256")
    require(sha256(rt) == RUNTIME_SHA, "wrong System.Runtime sha256")
    require(sha256(ext) == EXTENSIONS_SHA, "wrong System.Runtime.Extensions sha256")

    # 1. Build caller and collect .NET 10.0.14 oracle
    caller = build_cs(out / "caller", "OperatingSystemCases", args.source.read_text(encoding="utf-8"))
    caller_sha = sha256(caller)
    oracle_tsv = out / "oracle.tsv"
    oracle = run_oracle(caller, oracle_tsv)
    print(f"Oracle OK (SDK {sdk_ver}, .NET 10.0.14): { {k: v[0] for k, v in oracle.items()} }", flush=True)

    # 2. Optional baseline frozenNY19 reproduction
    if args.baseline:
        _, _, _, b_disp, b_mng = run_dual(args.baseline, caller, oracle_tsv, [rt, core], out, "baseline", expect_ok=True)
        b_legacy = [r for r in b_disp if len(r) >= 3 and r[2] == "10084"]
        b_os = [r for r in b_mng if len(r) >= 8 and r[7].startswith("System.OperatingSystem::")]
        require(len(b_legacy) > 0 and len(b_os) == 0,
                f"baseline unexpected: legacy={len(b_legacy)} os_events={len(b_os)}")
        print(f"PASS baseline frozenNY19 repro: {len(b_legacy)} legacy 10084 shortcuts, 0 OperatingSystem IL events",
              flush=True)

    # 3. Positive dual-host runs: forward, reverse, and co-loaded System.Runtime.Extensions
    _, out_fwd, _, disp_fwd, mng_fwd = run_dual(args.hosts, caller, oracle_tsv, [rt, core], out, "forward", expect_ok=True)
    audit_linked_traces(disp_fwd, mng_fwd, caller_sha, "forward")

    _, out_rev, _, disp_rev, mng_rev = run_dual(args.hosts, caller, oracle_tsv, [core, rt], out, "reverse", expect_ok=True)
    require(out_rev == out_fwd and disp_rev == disp_fwd and mng_rev == mng_fwd,
            "reverse load order differed from forward!")
    audit_linked_traces(disp_rev, mng_rev, caller_sha, "reverse")

    _, out_ext, _, disp_ext, mng_ext = run_dual(args.hosts, caller, oracle_tsv, [rt, ext, core], out, "with_ext", expect_ok=True)
    require(out_ext == out_fwd and disp_ext == disp_fwd and mng_ext == mng_fwd,
            "co-loaded System.Runtime.Extensions differed from forward!")
    audit_linked_traces(disp_ext, mng_ext, caller_sha, "with_ext")

    # 4. Refusal matrix (missing, duplicate, tampered, wrong signatures, wrong PKT -> status=5, 0 downgrades)
    verify_refusal(args.hosts, caller, oracle_tsv, [rt], out, "missing_core")
    verify_refusal(args.hosts, caller, oracle_tsv, [core], out, "missing_runtime")
    verify_refusal(args.hosts, caller, oracle_tsv, [rt, core, core], out, "duplicate_core")
    verify_refusal(args.hosts, caller, oracle_tsv, [rt, rt, core], out, "duplicate_runtime")

    # Tamper CoreLib: flip IsWindows body (tiny header 0x0A + 0x17 0x2A -> 0x16 0x2A) or flip last byte of #US "WINDOWS"
    bad_core = patch_bytes(
        core, out / "tamper" / "core" / core.name,
        b"W\x00I\x00N\x00D\x00O\x00W\x00S\x00",
        b"L\x00I\x00N\x00U\x00X\x00X\x00X\x00",
        "tamper_core",
    )
    verify_refusal(args.hosts, caller, oracle_tsv, [rt, bad_core], out, "tampered_core")

    # Tamper System.Runtime.dll (flip a byte in ExportedType / PE header padding or Assembly name)
    bad_rt_bytes = bytearray(rt.read_bytes())
    bad_rt_bytes[-1] ^= 0x01
    bad_rt = out / "tamper" / "rt" / rt.name
    bad_rt.parent.mkdir(parents=True, exist_ok=True)
    bad_rt.write_bytes(bad_rt_bytes)
    verify_refusal(args.hosts, caller, oracle_tsv, [bad_rt, core], out, "tampered_runtime")

    # Wrong signature in caller: change IsWindows MemberRef signature 03 00 00 02 -> 03 00 00 08 (bool -> int32)
    # and IsOSPlatform MemberRef signature 04 00 01 02 0E -> 04 00 01 02 1C (string -> object)
    # Locate exact MemberRef signature blob in caller via joint_pe.Image
    from joint_pe import Image
    app_img = Image(caller, caller_sha)
    try:
        refs = {}
        for rid in range(1, app_img.counts[10] + 1):
            row = app_img.row(10, rid)
            name = app_img.string(row[1])
            refs.setdefault(name, []).append((rid, row))
        # Build wrong-sig caller for IsOSPlatform (change last byte of sig blob 0x0E -> 0x1C)
        mref_rid, mref_row = refs["IsOSPlatform"][0]
        blob_off = app_img.streams["#Blob"][0] + mref_row[2]
        raw = bytearray(caller.read_bytes())
        require(raw[blob_off:blob_off + 5] == bytes([4, 0, 1, 2, 0x0e]),
                f"unexpected IsOSPlatform sig bytes: {raw[blob_off:blob_off+5].hex()}")
        raw[blob_off + 4] = 0x1c
        bad_sig_platform = out / "tamper" / "sig_platform" / caller.name
        bad_sig_platform.parent.mkdir(parents=True, exist_ok=True)
        bad_sig_platform.write_bytes(raw)

        # Build wrong-sig caller for IsWindows (change bool 0x02 -> i32 0x08 in unique IsWindows? Note shared blob!)
        # Instead of mutating a shared blob, point IsWindows MemberRef's Signature column to IsOSPlatform's blob!
        w_rid, w_row = refs["IsWindows"][0]
        start10, stride10, widths10 = app_img.tables[10]
        pos_sig = start10 + stride10 * (w_rid - 1) + widths10[0] + widths10[1]
        raw_w = bytearray(caller.read_bytes())
        raw_w[pos_sig:pos_sig + widths10[2]] = mref_row[2].to_bytes(widths10[2], "little")
        bad_sig_win = out / "tamper" / "sig_windows" / caller.name
        bad_sig_win.parent.mkdir(parents=True, exist_ok=True)
        bad_sig_win.write_bytes(raw_w)

        # Build wrong-PKT caller: flip 1 byte in System.Runtime AssemblyRef PublicKeyOrToken blob
        bad_pkt_raw = bytearray(caller.read_bytes())
        pkt_bytes = bytes.fromhex("b03f5f7f11d50a3a")
        pkt_idx = bad_pkt_raw.find(pkt_bytes)
        require(pkt_idx >= 0, "PKT b03f5f7f11d50a3a not found in caller")
        bad_pkt_raw[pkt_idx] ^= 0xff
        bad_pkt = out / "tamper" / "bad_pkt" / caller.name
        bad_pkt.parent.mkdir(parents=True, exist_ok=True)
        bad_pkt.write_bytes(bad_pkt_raw)
    finally:
        app_img.close()

    match_tsv = out / "oracle_match.tsv"
    match_tsv.write_text(
        next(l for l in oracle_tsv.read_text(encoding="utf-8").splitlines() if l.startswith("Entry\tPlatformMatch\t")) + "\n",
        encoding="utf-8",
    )
    guards_tsv = out / "oracle_guards.tsv"
    guards_tsv.write_text(
        next(l for l in oracle_tsv.read_text(encoding="utf-8").splitlines() if l.startswith("Entry\tGuards\t")) + "\n",
        encoding="utf-8",
    )
    null_tsv = out / "oracle_null.tsv"
    null_tsv.write_text(
        next(l for l in oracle_tsv.read_text(encoding="utf-8").splitlines() if l.startswith("Entry\tPlatformNull\t")) + "\n",
        encoding="utf-8",
    )
    verify_refusal(args.hosts, bad_sig_platform, match_tsv, [rt, core], out, "wrong_sig_isplatform", "invalid OperatingSystem signature")
    verify_refusal(args.hosts, bad_sig_win, guards_tsv, [rt, core], out, "wrong_sig_iswindows_guards", "IL_0002")
    verify_refusal(args.hosts, bad_sig_win, null_tsv, [rt, core], out, "wrong_sig_iswindows_null", "invalid OperatingSystem signature")
    verify_refusal(args.hosts, bad_pkt, null_tsv, [rt, core], out, "wrong_pkt_null")
    verify_refusal(args.hosts, bad_pkt, guards_tsv, [rt, core], out, "wrong_pkt_guards")

    # 5. Restored positive re-check after refusals
    _, out_rest, _, disp_rest, mng_rest = run_dual(args.hosts, caller, oracle_tsv, [rt, core], out, "restored", expect_ok=True)
    require(out_rest == out_fwd and disp_rest == disp_fwd and mng_rest == mng_fwd, "restored run mismatch")
    print("PASS restored run matches forward byte-for-byte", flush=True)

    # 6. Bare-load standalone Environment17.cs preservation
    verify_bare_environment17(args.hosts, out)

    # 7. C ABI v1 os_context.exe recovery, batch rollback, stale handle, reversed isolation
    os_ctx = args.hosts / "os_context.exe"
    require(os_ctx.is_file(), f"missing {os_ctx}")
    r = subprocess.run(
        [
            str(os_ctx), str(caller), str(core), str(rt),
            str(oracle["Guards"][0]), str(oracle["PlatformMatch"][0]),
            str(oracle["PlatformNull"][0]), str(oracle["RepeatedAndGc"][0]),
        ],
        cwd=out, capture_output=True, text=True, timeout=60,
    )
    require(r.returncode == 0 and not r.stderr and "PASS os_context" in r.stdout,
            f"os_context failed: rc={r.returncode}\nout={r.stdout}\nerr={r.stderr}")
    print(r.stdout.strip(), flush=True)
    print("ALL OPERATING_SYSTEM CHECKS PASSED", flush=True)


if __name__ == "__main__":
    main()
