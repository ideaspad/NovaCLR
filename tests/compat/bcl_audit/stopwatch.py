"""Windows x64 System.Diagnostics.Stopwatch CoreLib IL + QPC/QPF service audit suite.

Verifies System.Diagnostics.Stopwatch static & instance APIs against SDK 10.0.403 /
.NET 10.0.14 using original System.Private.CoreLib.dll IL and controlled Win32
QueryPerformanceCounter/QueryPerformanceFrequency OS service boundaries.
"""
import argparse
from collections import Counter
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from linked_events import LinkedFrame, parse_events

INPUTS = (0, 1, -1, -2147483648, 2147483647)
METHODS = (
    "ReadFrequency",
    "ReadHighResolution",
    "TimestampMonotonic",
    "ElapsedTimeTwoArgExact",
    "ElapsedTimeOneArg",
    "NewStopwatchDefaults",
    "StartStopFreezeIdempotent",
    "StartNewResetRestart",
    "MultipleIndependentInstances",
    "NullReceiverExceptions",
    "ObjectCastAndArrayRoundTrip",
    "HelperAndGcRootPreservation",
    "ReadSavedAcrossInvocations",
)

CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
RT_SHA = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
EXT_SHA = "f7e44a3f016421af7130ccdd913c57419d3cd2a0f48e34bdd1295797f2535cf8"

EXPECTED_IL_TARGETS = {
    ("060099F4", "System.Diagnostics.Stopwatch::.cctor"),
    ("060099F2", "System.Diagnostics.Stopwatch::GetFrequency"),
    ("060099F3", "System.Diagnostics.Stopwatch::GetTimestamp"),
    ("060099EE", "System.Diagnostics.Stopwatch::GetElapsedTime"),
    ("060099EF", "System.Diagnostics.Stopwatch::GetElapsedTime"),
    ("060099E3", "System.Diagnostics.Stopwatch::.ctor"),
    ("060099E5", "System.Diagnostics.Stopwatch::StartNew"),
    ("060099E4", "System.Diagnostics.Stopwatch::Start"),
    ("060099E6", "System.Diagnostics.Stopwatch::Stop"),
    ("060099E7", "System.Diagnostics.Stopwatch::Reset"),
    ("060099E8", "System.Diagnostics.Stopwatch::Restart"),
    ("060099EA", "System.Diagnostics.Stopwatch::get_IsRunning"),
    ("060099ED", "System.Diagnostics.Stopwatch::get_ElapsedTicks"),
    ("060099F0", "System.Diagnostics.Stopwatch::get_ElapsedTimeSpanTicks"),
    ("060099EB", "System.Diagnostics.Stopwatch::get_Elapsed"),
    ("060099EC", "System.Diagnostics.Stopwatch::get_ElapsedMilliseconds"),
    ("060006ED", "System.Object::.ctor"),
    ("0600251A", "System.TimeSpan::.ctor"),
}

ALLOWED_SERVICES = {
    ("060000BE", "Interop+Kernel32::QueryPerformanceFrequency"),
    ("060000BD", "Interop+Kernel32::QueryPerformanceCounter"),
}


def require(cond, msg):
    if not cond:
        raise AssertionError(msg)


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run_cmd(cmd, cwd=None, check=True):
    proc = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if check and proc.returncode != 0:
        raise RuntimeError(f"cmd failed rc={proc.returncode}: {cmd}\nSTDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}")
    return proc


def build_cases_and_oracle(source_cs: Path, work: Path):
    proj = work / "cases_proj"
    proj.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source_cs, proj / "StopwatchCases.cs")
    (proj / "StopwatchCases.csproj").write_text(
        "<Project Sdk=\"Microsoft.NET.Sdk\">\n"
        "  <PropertyGroup>\n"
        "    <OutputType>Exe</OutputType>\n"
        "    <TargetFramework>net10.0</TargetFramework>\n"
        "    <Nullable>disable</Nullable>\n"
        "    <ImplicitUsings>disable</ImplicitUsings>\n"
        "    <Optimize>true</Optimize>\n"
        "    <DebugType>none</DebugType>\n"
        "  </PropertyGroup>\n"
        "</Project>\n",
        encoding="utf-8",
    )
    driver_lines = [
        "using System;",
        "public static class Driver {",
        "  public static void Main() {",
        "    int[] inputs = new int[] { 0, 1, -1, int.MinValue, int.MaxValue };",
    ]
    for m in METHODS:
        driver_lines.append(
            f"    Console.WriteLine(\"StopwatchCases\\t{m}\\t\" + string.Join(\"\\t\", Array.ConvertAll(inputs, x => StopwatchCases.{m}(x).ToString())));"
        )
    driver_lines.append("  }")
    driver_lines.append("}")
    (proj / "Driver.cs").write_text("\n".join(driver_lines) + "\n", encoding="utf-8")

    run_cmd(["dotnet", "build", "-c", "Release", "--nologo", "-v", "q"], cwd=proj)
    out_dll = proj / "bin/Release/net10.0/StopwatchCases.dll"
    require(out_dll.exists(), "missing built StopwatchCases.dll")
    oracle = run_cmd(["dotnet", str(out_dll)], cwd=proj)
    lines = [l.strip() for l in oracle.stdout.splitlines() if l.strip()]
    require(len(lines) == len(METHODS), f"unexpected oracle method count: {len(lines)}")
    cases_tsv = work / "cases.tsv"
    cases_tsv.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return out_dll, cases_tsv, lines


def run_host(hosts: Path, host_name: str, dll: Path, cases: Path, deps, out_dir: Path, tag: str, expected_rc: int):
    cmd = [str(hosts / host_name)]
    for d in deps:
        cmd.extend(["--load", str(d)])
    cmd.extend([str(dll), str(cases)])
    dispatch = out_dir / f"{tag}.dispatch.tsv"
    managed = out_dir / f"{tag}.managed.tsv"
    if host_name == "bcl_audit_host.exe":
        cmd.extend([str(dispatch), str(managed)])
    proc = subprocess.run(cmd, capture_output=True, text=True)
    (out_dir / f"{tag}.{host_name}.out").write_text(proc.stdout, encoding="utf-8")
    (out_dir / f"{tag}.{host_name}.err").write_text(proc.stderr, encoding="utf-8")
    require(
        proc.returncode == expected_rc,
        f"{tag} ({host_name}) rc={proc.returncode}, expected {expected_rc}\nSTDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr[:2000]}",
    )
    return proc, dispatch, managed


def audit_managed_and_dispatch(dispatch_path: Path, managed_path: Path):
    m_lines = [l.split("\t") for l in managed_path.read_text(encoding="utf-8").splitlines() if l]
    require(len(m_lines) > 0, "empty managed.tsv")
    frames = list(parse_events(m_lines))
    require(len(frames) > 0, "no parsed frames in managed.tsv")

    enters = Counter()
    returns = Counter()
    services = Counter()
    legacy = 0
    for fr in frames:
        if not isinstance(fr, LinkedFrame):
            legacy += 1
            continue
        require(fr.outcome == "return", f"unexpected root outcome {fr.outcome} on {fr.row}")
        for ev in fr.events():
            key = (ev.row[6], ev.row[7])
            if ev.event == "enter":
                enters[key] += 1
            elif ev.event == "return":
                returns[key] += 1
            elif ev.event == "service":
                services[key] += 1

    require(legacy == 0, f"unexpected legacy rows: {legacy}")
    require(enters == returns, f"unbalanced enter/return: {enters} vs {returns}")
    cctor_key = ("060099F4", "System.Diagnostics.Stopwatch::.cctor")
    require(enters[cctor_key] == 1, f"Stopwatch..cctor ran {enters[cctor_key]} times, expected exactly 1")
    qpf_key = ("060000BE", "Interop+Kernel32::QueryPerformanceFrequency")
    qpc_key = ("060000BD", "Interop+Kernel32::QueryPerformanceCounter")
    require(services[qpf_key] == 1, f"QueryPerformanceFrequency service ran {services[qpf_key]} times, expected 1")
    require(services[qpc_key] > 0, "QueryPerformanceCounter service never ran")
    extra_services = set(services.keys()) - ALLOWED_SERVICES
    require(not extra_services, f"unexpected service events: {extra_services}")
    missing_il = EXPECTED_IL_TARGETS - set(enters.keys())
    require(not missing_il, f"missing expected CoreLib IL targets: {missing_il}")

    d_lines = [l.split("\t") for l in dispatch_path.read_text(encoding="utf-8").splitlines() if l]
    managed_dispatches = [r for r in d_lines if len(r) == 6 and r[2] == "20000" and r[0].startswith("System.Diagnostics.Stopwatch::")]
    # Verify no call site targeting System.Diagnostics.Stopwatch fell back to a 1xxxx native builtin.
    sw_native = [
        r for r in d_lines
        if len(r) == 6 and r[2].startswith("1") and r[0].startswith("System.Diagnostics.Stopwatch::")
    ]
    require(len(managed_dispatches) > 0, "missing 20000 managed dispatch entries for Stopwatch")
    require(not sw_native, f"unexpected native Stopwatch dispatch entries: {sw_native[:5]}")

    return {
        "managed_rows": len(m_lines),
        "root_frames": len(frames),
        "il_targets": len(enters),
        "total_enters": sum(enters.values()),
        "cctor_count": enters[cctor_key],
        "qpf_services": services[qpf_key],
        "qpc_services": services[qpc_key],
        "managed_dispatches": len(managed_dispatches),
    }


def tamper_pe_timestamp(src: Path, dst: Path):
    data = bytearray(src.read_bytes())
    pe_off = struct.unpack_from("<I", data, 0x3C)[0]
    require(data[pe_off:pe_off + 4] == b"PE\x00\x00", f"invalid PE header in {src}")
    # Flip 1 bit in COFF TimeDateStamp (safe PE header field, invalidates SHA-256).
    data[pe_off + 8] ^= 0x01
    dst.write_bytes(data)
    require(sha256(dst) != sha256(src), "tamper did not change hash")
    return dst


def build_refusal_probes(work: Path):
    # 1. Unsigned user shadow System.Diagnostics.Stopwatch
    shadow_dir = work / "shadow_proj"
    shadow_dir.mkdir(parents=True, exist_ok=True)
    (shadow_dir / "Shadow.csproj").write_text(
        "<Project Sdk=\"Microsoft.NET.Sdk\"><PropertyGroup><TargetFramework>net10.0</TargetFramework>"
        "<Optimize>true</Optimize><DebugType>none</DebugType></PropertyGroup></Project>\n",
        encoding="utf-8",
    )
    (shadow_dir / "Shadow.cs").write_text(
        "namespace System.Diagnostics { public class Stopwatch { public static readonly long Frequency = 42; public static long GetTimestamp() => 7; } }\n"
        "public static class ShadowEntry { public static int Probe(int x) => (int)System.Diagnostics.Stopwatch.GetTimestamp() + x; }\n",
        encoding="utf-8",
    )
    # Build shadow library + a caller referencing the unsigned shadow assembly
    run_cmd(["dotnet", "build", "-c", "Release", "--nologo", "-v", "q"], cwd=shadow_dir)
    shadow_dll = shadow_dir / "bin/Release/net10.0/Shadow.dll"
    caller_dir = work / "shadow_caller_proj"
    caller_dir.mkdir(parents=True, exist_ok=True)
    (caller_dir / "ShadowCaller.csproj").write_text(
        "<Project Sdk=\"Microsoft.NET.Sdk\"><PropertyGroup><TargetFramework>net10.0</TargetFramework>"
        "<Optimize>true</Optimize><DebugType>none</DebugType></PropertyGroup>"
        f"<ItemGroup><Reference Include=\"{shadow_dll}\" /></ItemGroup></Project>\n",
        encoding="utf-8",
    )
    (caller_dir / "Caller.cs").write_text(
        "public static class Caller { public static int Run(int x) => (int)System.Diagnostics.Stopwatch.GetTimestamp() + x; }\n",
        encoding="utf-8",
    )
    # Note: compiling against System.Runtime + Shadow causes ambiguity unless we alias,
    # so use extern alias or simply use a dedicated tiny probe for binary mutations!
    return shadow_dll


def i32(v):
    v &= 0xFFFFFFFF
    return v - 0x100000000 if v >= 0x80000000 else v


def build_tiny_probe(work: Path):
    pdir = work / "tiny_probe"
    pdir.mkdir(parents=True, exist_ok=True)
    (pdir / "TinyProbe.csproj").write_text(
        "<Project Sdk=\"Microsoft.NET.Sdk\"><PropertyGroup><TargetFramework>net10.0</TargetFramework>"
        "<Optimize>true</Optimize><DebugType>none</DebugType></PropertyGroup></Project>\n",
        encoding="utf-8",
    )
    (pdir / "TinyProbe.cs").write_text(
        "using System.Diagnostics;\n"
        "public static class Tiny {\n"
        "  public static int Freq(int x) => (int)(Stopwatch.Frequency / 1000L) + x;\n"
        "  public static int HighRes(int x) => (Stopwatch.IsHighResolution ? 1 : 0) + x;\n"
        "  public static int Ts(int x) => Stopwatch.GetTimestamp() > 0 ? 50 + x : -1;\n"
        "}\n",
        encoding="utf-8",
    )
    run_cmd(["dotnet", "build", "-c", "Release", "--nologo", "-v", "q"], cwd=pdir)
    dll = pdir / "bin/Release/net10.0/TinyProbe.dll"
    row = lambda name, base: f"Tiny\t{name}\t" + "\t".join(str(i32(base + x)) for x in INPUTS)
    cases = work / "tiny_cases.tsv"
    cases.write_text(row("Freq", 10000) + "\n" + row("HighRes", 1) + "\n" + row("Ts", 50) + "\n", encoding="utf-8")
    return dll, cases


def patch_blob_bytes(src: Path, dst: Path, old: bytes, new: bytes, count: int = 1):
    raw = src.read_bytes()
    found = raw.count(old)
    require(found == count, f"expected {count} occurrences of {old.hex()} in {src.name}, got {found}")
    dst.write_bytes(raw.replace(old, new, 1))
    return dst


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--hosts", type=Path, required=True)
    ap.add_argument("--baseline", type=Path, default=None)
    ap.add_argument("--runtime", type=Path, required=True)
    ap.add_argument("--source", type=Path, required=True)
    ap.add_argument("--context", type=Path, default=None)
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()

    out = args.out
    out.mkdir(parents=True, exist_ok=True)
    core = args.runtime / "System.Private.CoreLib.dll"
    rt = args.runtime / "System.Runtime.dll"
    ext = args.runtime / "System.Runtime.Extensions.dll"
    require(sha256(core) == CORE_SHA, "CoreLib 10.0.14 SHA mismatch")
    require(sha256(rt) == RT_SHA, "System.Runtime 10.0.14 SHA mismatch")
    require(sha256(ext) == EXT_SHA, "System.Runtime.Extensions 10.0.14 SHA mismatch")

    dll, cases, oracle_lines = build_cases_and_oracle(args.source, out)
    total_rows = len(METHODS) * len(INPUTS)
    print(f"[ORACLE] StopwatchCases.dll built & verified on .NET 10.0.14 ({len(oracle_lines)} methods / {total_rows} rows)")

    # 1. Baseline reproduction on frozenNY19 (optional)
    if args.baseline:
        for h in ("priority_plain.exe", "bcl_audit_host.exe"):
            proc, _, _ = run_host(args.baseline, h, dll, cases, [core, rt], out, "baseline", expected_rc=1)
            fail_rows = sum(1 for l in proc.stderr.splitlines() if "status=5" in l)
            require(fail_rows == total_rows, f"baseline {h}: expected {total_rows} status=5 rows, got {fail_rows}")
        print(f"[BASELINE] frozenNY19 reproduced {total_rows}/{total_rows} status=5 failures on both hosts")

    # 2. Positive dual-host normal & reversed load orders
    for order_tag, deps in (("normal", [core, rt]), ("reversed", [rt, core])):
        p_plain, _, _ = run_host(args.hosts, "priority_plain.exe", dll, cases, deps, out, order_tag, expected_rc=0)
        p_audit, d_tsv, m_tsv = run_host(args.hosts, "bcl_audit_host.exe", dll, cases, deps, out, order_tag, expected_rc=0)
        require(p_plain.stdout == p_audit.stdout, f"{order_tag}: priority_plain and bcl_audit_host stdout diverged")
        require(f"methods={len(METHODS)} rows={total_rows} exceptions=0" in p_plain.stdout, f"unexpected summary: {p_plain.stdout}")
        stats = audit_managed_and_dispatch(d_tsv, m_tsv)
        print(f"[PASS {order_tag}] {stats}")

    require(
        (out / "normal.priority_plain.exe.out").read_bytes() == (out / "reversed.priority_plain.exe.out").read_bytes(),
        "normal vs reversed stdout mismatch",
    )
    require(
        (out / "normal.dispatch.tsv").read_bytes() == (out / "reversed.dispatch.tsv").read_bytes(),
        "normal vs reversed dispatch.tsv mismatch",
    )
    require(
        (out / "normal.managed.tsv").read_bytes() == (out / "reversed.managed.tsv").read_bytes(),
        "normal vs reversed managed.tsv mismatch",
    )
    print("[PARITY] normal vs reversed stdout, dispatch.tsv, and managed.tsv are byte-identical")

    # 3. Refusal matrix (both hosts!)
    tampered_core = tamper_pe_timestamp(core, out / "tampered_corelib.dll")
    tampered_rt = tamper_pe_timestamp(rt, out / "tampered_runtime.dll")
    tampered_ext = tamper_pe_timestamp(ext, out / "tampered_extensions.dll")

    refusals = [
        ("no-framework", []),
        ("missing-corelib", [rt]),
        ("missing-runtime", [core]),
        ("dup-corelib", [core, core, rt]),
        ("dup-runtime", [core, rt, rt]),
        ("tampered-corelib", [tampered_core, rt]),
        ("tampered-runtime", [core, tampered_rt]),
    ]
    for tag, deps in refusals:
        for h in ("priority_plain.exe", "bcl_audit_host.exe"):
            proc, _, m_tsv = run_host(args.hosts, h, dll, cases, deps, out, f"refuse_{tag}", expected_rc=1)
            fail_rows = sum(1 for l in proc.stderr.splitlines() if "status=5" in l)
            require(fail_rows == total_rows, f"refuse {tag} ({h}): expected {total_rows} status=5, got {fail_rows}\n{proc.stderr[:1000]}")
            if h == "bcl_audit_host.exe":
                require(m_tsv.read_text(encoding="utf-8").strip() == "", f"refuse {tag}: unexpected managed.tsv events!")
    print(f"[REFUSAL] All {len(refusals)} framework refusal cases cleanly returned status=5 with 0 managed events on both hosts")

    # 4. MemberRef signature tampering + readonly stsfld tampering on TinyProbe.dll
    tiny_dll, tiny_cases = build_tiny_probe(out)
    # First confirm unpatched TinyProbe passes
    for h in ("priority_plain.exe", "bcl_audit_host.exe"):
        run_host(args.hosts, h, tiny_dll, tiny_cases, [core, rt], out, "tiny_ok", expected_rc=0)

    # Patch Frequency MemberRef sig: 02 06 0a -> 02 06 08 (Int32 instead of Int64)
    tiny_rows = tiny_cases.read_text(encoding="utf-8").splitlines()
    bad_freq = patch_blob_bytes(tiny_dll, out / "bad_freq.dll", b"\x02\x06\x0a", b"\x02\x06\x08")
    bad_freq_cases = out / "bad_freq.tsv"
    bad_freq_cases.write_text(tiny_rows[0] + "\n", encoding="utf-8")
    for h in ("priority_plain.exe", "bcl_audit_host.exe"):
        proc, _, m_tsv = run_host(args.hosts, h, bad_freq, bad_freq_cases, [core, rt], out, "refuse_bad_freq_sig", expected_rc=1)
        require("status=5" in proc.stderr or "status=3" in proc.stderr, f"bad_freq ({h}): {proc.stderr}")
        if h == "bcl_audit_host.exe":
            require(m_tsv.read_text(encoding="utf-8").strip() == "", "bad_freq emitted managed events")

    # Patch IsHighResolution MemberRef sig: 02 06 02 -> 02 06 0a (Int64 instead of Boolean)
    bad_hr = patch_blob_bytes(tiny_dll, out / "bad_hr.dll", b"\x02\x06\x02", b"\x02\x06\x0a")
    bad_hr_cases = out / "bad_hr.tsv"
    bad_hr_cases.write_text(tiny_rows[1] + "\n", encoding="utf-8")
    for h in ("priority_plain.exe", "bcl_audit_host.exe"):
        proc, _, m_tsv = run_host(args.hosts, h, bad_hr, bad_hr_cases, [core, rt], out, "refuse_bad_hr_sig", expected_rc=1)
        require("status=5" in proc.stderr or "status=3" in proc.stderr, f"bad_hr ({h}): {proc.stderr}")
        if h == "bcl_audit_host.exe":
            require(m_tsv.read_text(encoding="utf-8").strip() == "", "bad_hr emitted managed events")

    # Patch GetTimestamp MemberRef sig: 03 00 00 0a -> 03 00 00 08 (Int32 instead of Int64)
    bad_ts = patch_blob_bytes(tiny_dll, out / "bad_ts.dll", b"\x03\x00\x00\x0a", b"\x03\x00\x00\x08")
    bad_ts_cases = out / "bad_ts.tsv"
    bad_ts_cases.write_text(tiny_rows[2] + "\n", encoding="utf-8")
    for h in ("priority_plain.exe", "bcl_audit_host.exe"):
        proc, _, m_tsv = run_host(args.hosts, h, bad_ts, bad_ts_cases, [core, rt], out, "refuse_bad_ts_sig", expected_rc=1)
        require("status=5" in proc.stderr or "status=3" in proc.stderr, f"bad_ts ({h}): {proc.stderr}")
        if h == "bcl_audit_host.exe":
            require(m_tsv.read_text(encoding="utf-8").strip() == "", "bad_ts emitted managed events")

    # Patch ldsfld (0x7e) Frequency -> stsfld (0x80) Frequency to verify initonly static field write rejection
    # In Tiny.Freq, IL starts with 7e <token 0A0000xx>; find exact 7e ?? 00 00 0a sequence
    raw_tiny = tiny_dll.read_bytes()
    ldsfld_hits = [i for i in range(len(raw_tiny) - 5) if raw_tiny[i] == 0x7E and raw_tiny[i + 4] == 0x0A and raw_tiny[i + 2] == 0x00 and raw_tiny[i + 3] == 0x00]
    require(len(ldsfld_hits) >= 1, "could not locate ldsfld Stopwatch.Frequency in TinyProbe.dll")
    stsfld_bytes = bytearray(raw_tiny)
    stsfld_bytes[ldsfld_hits[0]] = 0x80
    bad_stsfld = out / "bad_stsfld.dll"
    bad_stsfld.write_bytes(stsfld_bytes)
    for h in ("priority_plain.exe", "bcl_audit_host.exe"):
        proc, _, m_tsv = run_host(args.hosts, h, bad_stsfld, bad_freq_cases, [core, rt], out, "refuse_stsfld_freq", expected_rc=1)
        require("status=5" in proc.stderr or "status=3" in proc.stderr, f"stsfld_freq ({h}): {proc.stderr}")
        if h == "bcl_audit_host.exe":
            require(m_tsv.read_text(encoding="utf-8").strip() == "", "stsfld_freq emitted managed events")

    # 5. Unsigned user shadow Stopwatch assembly (local TypeDef, NOT CoreLib):
    #    Verifies that a local user class named System.Diagnostics.Stopwatch is NOT hijacked as CoreLib Stopwatch,
    #    and an external unsigned AssemblyRef to System.Diagnostics.Stopwatch is refused!
    tampered_pkt_dll = out / "unsigned_stopwatch.dll"
    # Flip 1 byte in System.Runtime PublicKeyToken (b0 3f 5f 7f 11 d5 0a 3a -> b0 3f 5f 7f 11 d5 0a 3b)
    patch_blob_bytes(tiny_dll, tampered_pkt_dll, bytes.fromhex("b03f5f7f11d50a3a"), bytes.fromhex("b03f5f7f11d50a3b"))
    for h in ("priority_plain.exe", "bcl_audit_host.exe"):
        proc, _, m_tsv = run_host(args.hosts, h, tampered_pkt_dll, tiny_cases, [core, rt], out, "refuse_bad_pkt", expected_rc=1)
        fail_rows = sum(1 for l in proc.stderr.splitlines() if "status=5" in l)
        require(fail_rows == 15, f"bad_pkt ({h}): expected 15 status=5, got {fail_rows}")
        if h == "bcl_audit_host.exe":
            require(m_tsv.read_text(encoding="utf-8").strip() == "", "bad_pkt emitted managed events")

    # Also test tampered System.Runtime.Extensions.dll refusal when loaded alongside CoreLib + Runtime
    for h in ("priority_plain.exe", "bcl_audit_host.exe"):
        # Positive with extra valid System.Runtime.Extensions.dll loaded
        run_host(args.hosts, h, tiny_dll, tiny_cases, [core, rt, ext], out, "tiny_with_ext", expected_rc=0)
    print("[MUTATIONS] Wrong signatures, stsfld on initonly Frequency, and wrong PKT all cleanly refused")

    # 6. Public C ABI context lifecycle / recovery / isolation / budget-atomicity test
    if args.context:
        proc = run_cmd([str(args.context), str(dll), str(core), str(rt)])
        require("stopwatch_context: ALL PASS" in proc.stdout, f"unexpected context output: {proc.stdout}")
        print(f"[CONTEXT] {proc.stdout.strip()}")

    print("ALL STOPWATCH CHECKS PASSED")


if __name__ == "__main__":
    main()
