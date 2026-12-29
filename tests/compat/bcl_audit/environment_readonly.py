"""Windows x64 System.Environment read-only CoreLib IL + OS/VM service audit suite.

Verifies System.Environment read-only properties against SDK 10.0.403 / .NET 10.0.14
using original System.Private.CoreLib.dll IL and minimal controlled OS/VM services
(Environment_GetProcessorCount QCall, GetTickCount64, GetCurrentProcessId, GetSystemInfo,
and existing get_CurrentManagedThreadId InternalCall).
"""
import argparse
from collections import Counter
import hashlib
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
    "TickCountMonotonic",
    "TickCount64Monotonic",
    "ProcessorCountExact",
    "ProcessIdStable",
    "SystemPageSizeExact",
    "Is64BitFlags",
    "NewLineExactAndInterned",
    "HasShutdownStartedFalse",
    "CurrentManagedThreadIdStable",
    "CombinedConsistency",
)

CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
RT_SHA = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
EXT_SHA = "f7e44a3f016421af7130ccdd913c57419d3cd2a0f48e34bdd1295797f2535cf8"

EXPECTED_ENV_IL_TARGETS = {
    ("0600058F", "System.Environment::.cctor"),
    ("06000555", "System.Environment::get_ProcessorCount"),
    ("06000558", "System.Environment::get_HasShutdownStarted"),
    ("06000565", "System.Environment::get_ProcessId"),
    ("06000580", "System.Environment::GetProcessId"),
    ("06000567", "System.Environment::get_Is64BitProcess"),
    ("06000568", "System.Environment::get_Is64BitOperatingSystem"),
    ("06000569", "System.Environment::get_NewLine"),
    ("0600056C", "System.Environment::get_SystemPageSize"),
    ("0600057C", "System.Environment::GetSystemPageSize"),
    ("0600056D", "System.Environment::get_TickCount"),
    ("06000589", "System.Environment::get_TickCount64"),
}

EXPECTED_ENV_SERVICES = {
    ("06000553", "System.Environment::GetProcessorCount"),
    ("06000099", "Interop+Kernel32::GetTickCount64"),
    ("06000097", "Interop+Kernel32::GetCurrentProcessId"),
    ("060000AA", "Interop+Kernel32::GetSystemInfo"),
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


def i32(v):
    v &= 0xFFFFFFFF
    return v - 0x100000000 if v >= 0x80000000 else v


def build_cases_and_oracle(source_cs: Path, work: Path):
    proj = work / "cases_proj"
    proj.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source_cs, proj / "EnvironmentReadonlyCases.cs")
    (proj / "EnvironmentReadonlyCases.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk">\n'
        '  <PropertyGroup>\n'
        '    <OutputType>Exe</OutputType>\n'
        '    <TargetFramework>net10.0</TargetFramework>\n'
        '    <Nullable>disable</Nullable>\n'
        '    <ImplicitUsings>disable</ImplicitUsings>\n'
        '    <Optimize>true</Optimize>\n'
        '    <DebugType>none</DebugType>\n'
        '  </PropertyGroup>\n'
        '</Project>\n',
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
            f'    Console.WriteLine("EnvironmentReadonlyCases\\t{m}\\t" + string.Join("\\t", Array.ConvertAll(inputs, x => EnvironmentReadonlyCases.{m}(x).ToString())));'
        )
    driver_lines.append("  }")
    driver_lines.append("}")
    (proj / "Driver.cs").write_text("\n".join(driver_lines) + "\n", encoding="utf-8")

    run_cmd(["dotnet", "build", "-c", "Release", "--nologo", "-v", "q"], cwd=proj)
    out_dll = proj / "bin/Release/net10.0/EnvironmentReadonlyCases.dll"
    require(out_dll.exists(), "missing built EnvironmentReadonlyCases.dll")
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
    missing_il = EXPECTED_ENV_IL_TARGETS - set(enters.keys())
    require(not missing_il, f"missing expected Environment CoreLib IL targets: {missing_il}")

    cctor_key = ("0600058F", "System.Environment::.cctor")
    qcall_proc = ("06000553", "System.Environment::GetProcessorCount")
    svc_pid = ("06000097", "Interop+Kernel32::GetCurrentProcessId")
    svc_sysinfo = ("060000AA", "Interop+Kernel32::GetSystemInfo")
    svc_ticks = ("06000099", "Interop+Kernel32::GetTickCount64")

    require(enters[cctor_key] == 1, f"Environment..cctor ran {enters[cctor_key]} times, expected 1")
    require(services[qcall_proc] == 1, f"GetProcessorCount service ran {services[qcall_proc]} times, expected 1")
    require(services[svc_pid] == 1, f"GetCurrentProcessId service ran {services[svc_pid]} times, expected 1 (cached in s_processId)")
    require(services[svc_sysinfo] == 1, f"GetSystemInfo service ran {services[svc_sysinfo]} times, expected 1 (cached in s_systemPageSize)")
    require(services[svc_ticks] > 0, "GetTickCount64 service never ran")

    env_services = {k for k in services if k[1].startswith(("System.Environment::", "Interop+Kernel32::"))}
    require(env_services == EXPECTED_ENV_SERVICES, f"unexpected Environment service set: {env_services}")

    d_lines = [l.split("\t") for l in dispatch_path.read_text(encoding="utf-8").splitlines() if l]
    managed_env = [r for r in d_lines if len(r) == 6 and r[2] == "20000" and r[0].startswith("System.Environment::")]
    legacy_appdomain = [r for r in d_lines if len(r) == 6 and r[2] == "10084"]
    thread_id_calls = [r for r in d_lines if len(r) == 6 and r[3] == "06000548"]
    require(len(managed_env) > 0, "missing 20000 managed dispatch entries for System.Environment")
    require(not legacy_appdomain, f"unexpected legacy 10084 AppDomain fallback: {legacy_appdomain[:5]}")
    require(len(thread_id_calls) > 0, "missing 06000548 LinkedCurrentManagedThreadId dispatch entries")

    return {
        "managed_rows": len(m_lines),
        "root_frames": len(frames),
        "env_il_targets": len(EXPECTED_ENV_IL_TARGETS),
        "total_enters": sum(enters.values()),
        "cctor": enters[cctor_key],
        "qcall_proc": services[qcall_proc],
        "svc_pid": services[svc_pid],
        "svc_sysinfo": services[svc_sysinfo],
        "svc_ticks": services[svc_ticks],
        "managed_env_dispatches": len(managed_env),
        "thread_id_dispatches": len(thread_id_calls),
    }


def tamper_pe_timestamp(src: Path, dst: Path):
    data = bytearray(src.read_bytes())
    pe_off = struct.unpack_from("<I", data, 0x3C)[0]
    require(data[pe_off:pe_off + 4] == b"PE\x00\x00", f"invalid PE header in {src}")
    data[pe_off + 8] ^= 0x01
    dst.write_bytes(data)
    require(sha256(dst) != sha256(src), "tamper did not change hash")
    return dst


def patch_blob_bytes(src: Path, dst: Path, old: bytes, new: bytes, count: int = 1):
    raw = src.read_bytes()
    found = raw.count(old)
    require(found == count, f"expected {count} occurrences of {old.hex()} in {src.name}, got {found}")
    dst.write_bytes(raw.replace(old, new, 1))
    return dst


def build_mutating_probe(work: Path):
    pdir = work / "mutating_probe"
    pdir.mkdir(parents=True, exist_ok=True)
    (pdir / "Mutating.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><TargetFramework>net10.0</TargetFramework>'
        '<Optimize>true</Optimize><DebugType>none</DebugType></PropertyGroup></Project>\n',
        encoding="utf-8",
    )
    (pdir / "Mutating.cs").write_text(
        'using System;\n'
        'public static class Mutating {\n'
        '  public static int DoExit(int x) { Environment.Exit(0); return x; }\n'
        '  public static int DoFailFast(int x) { Environment.FailFast("nope"); return x; }\n'
        '  public static int DoSetEnv(int x) { Environment.SetEnvironmentVariable("NOVACLR_Z804_FORBIDDEN", "1"); return x; }\n'
        '}\n',
        encoding="utf-8",
    )
    run_cmd(["dotnet", "build", "-c", "Release", "--nologo", "-v", "q"], cwd=pdir)
    dll = pdir / "bin/Release/net10.0/Mutating.dll"
    cases = work / "mutating_cases.tsv"
    cases.write_text(
        "Mutating\tDoExit\t0\t1\t-1\t-2147483648\t2147483647\n"
        "Mutating\tDoFailFast\t0\t1\t-1\t-2147483648\t2147483647\n"
        "Mutating\tDoSetEnv\t0\t1\t-1\t-2147483648\t2147483647\n",
        encoding="utf-8",
    )
    return dll, cases


def build_sig_probe(work: Path):
    pdir = work / "sig_probe"
    pdir.mkdir(parents=True, exist_ok=True)
    (pdir / "SigProbe.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><TargetFramework>net10.0</TargetFramework>'
        '<Optimize>true</Optimize><DebugType>none</DebugType></PropertyGroup></Project>\n',
        encoding="utf-8",
    )
    (pdir / "SigProbe.cs").write_text(
        'using System;\n'
        'public static class SigProbe {\n'
        '  public static int Proc(int x) => Environment.ProcessorCount > 0 ? 10 + x : -1;\n'
        '  public static int T64(int x) => Environment.TickCount64 >= 0L ? 20 + x : -1;\n'
        '  public static int Nl(int x) => Environment.NewLine != null ? 30 + x : -1;\n'
        '}\n',
        encoding="utf-8",
    )
    run_cmd(["dotnet", "build", "-c", "Release", "--nologo", "-v", "q"], cwd=pdir)
    dll = pdir / "bin/Release/net10.0/SigProbe.dll"
    row = lambda name, base: f"SigProbe\t{name}\t" + "\t".join(str(i32(base + x)) for x in INPUTS)
    cases = work / "sig_cases.tsv"
    cases.write_text(row("Proc", 10) + "\n" + row("T64", 20) + "\n" + row("Nl", 30) + "\n", encoding="utf-8")
    return dll, cases


def check_bare_environment17(hosts: Path, work: Path):
    pdir = work / "env17_bare"
    pdir.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(ROOT / "tests/compat/priority/Environment17.cs", pdir / "Environment17.cs")
    (pdir / "Env17.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><OutputType>Exe</OutputType>'
        '<TargetFramework>net10.0</TargetFramework><Optimize>true</Optimize><DebugType>none</DebugType>'
        '</PropertyGroup></Project>\n',
        encoding="utf-8",
    )
    (pdir / "Main.cs").write_text(
        'using System;\n'
        'public static class Run17 {\n'
        '  public static void Main() {\n'
        '    int[] xs = new int[] { 0, 1, -1, int.MinValue, int.MaxValue };\n'
        '    string[] names = new string[] { "ContextData", "MissingKey", "Switches", "Shape", "Machine", "Versions", "OperatingSystems" };\n'
        '    Func<int,int>[] fns = new Func<int,int>[] {\n'
        '      EnvironmentCases.ContextData, EnvironmentCases.MissingKey, EnvironmentCases.Switches,\n'
        '      EnvironmentCases.Shape, EnvironmentCases.Machine, EnvironmentCases.Versions, EnvironmentCases.OperatingSystems\n'
        '    };\n'
        '    for (int i = 0; i < names.Length; i++)\n'
        '      Console.WriteLine("EnvironmentCases\\t" + names[i] + "\\t" + string.Join("\\t", Array.ConvertAll(xs, v => fns[i](v).ToString())));\n'
        '  }\n'
        '}\n',
        encoding="utf-8",
    )
    run_cmd(["dotnet", "build", "-c", "Release", "--nologo", "-v", "q"], cwd=pdir)
    dll = pdir / "bin/Release/net10.0/Env17.dll"
    oracle = run_cmd(["dotnet", str(dll)], cwd=pdir)
    cases = work / "env17_cases.tsv"
    cases.write_text(oracle.stdout, encoding="utf-8")
    for h in ("priority_plain.exe", "bcl_audit_host.exe"):
        run_host(hosts, h, dll, cases, [], work, "env17_bare", expected_rc=0)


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
    print(f"[ORACLE] EnvironmentReadonlyCases.dll built & verified on .NET 10.0.14 ({len(oracle_lines)} methods / {total_rows} rows)")

    # 1. Baseline reproduction on frozenNY19
    if args.baseline:
        for h in ("priority_plain.exe", "bcl_audit_host.exe"):
            proc, d_tsv, m_tsv = run_host(args.baseline, h, dll, cases, [core, rt], out, "baseline", expected_rc=1)
            fail_rows = sum(1 for l in proc.stderr.splitlines() if "status=5" in l)
            require(fail_rows == 10, f"baseline {h}: expected 10 status=5 rows (ProcessorCountExact + CombinedConsistency), got {fail_rows}")
            if h == "bcl_audit_host.exe":
                env_enters = [l for l in m_tsv.read_text(encoding="utf-8").splitlines() if "\tSystem.Environment::" in l]
                legacy_10084 = [l for l in d_tsv.read_text(encoding="utf-8").splitlines() if "\t10084\t" in l]
                require(len(env_enters) == 0 and len(legacy_10084) > 0, "baseline did not show legacy 10084 native shortcuts")
        print("[BASELINE] frozenNY19 reproduced 10 status=5 ProcessorCount failures + legacy 10084 native shortcuts (0 Environment IL events)")

    # 2. Positive dual-host normal & reversed load orders
    for order_tag, deps in (("normal", [core, rt]), ("reversed", [rt, core])):
        p_plain, _, _ = run_host(args.hosts, "priority_plain.exe", dll, cases, deps, out, order_tag, expected_rc=0)
        p_audit, d_tsv, m_tsv = run_host(args.hosts, "bcl_audit_host.exe", dll, cases, deps, out, order_tag, expected_rc=0)
        require(p_plain.stdout == p_audit.stdout, f"{order_tag}: priority_plain and bcl_audit_host stdout diverged")
        require(f"methods={len(METHODS)} rows={total_rows} exceptions=0" in p_plain.stdout, f"unexpected summary: {p_plain.stdout}")
        stats = audit_managed_and_dispatch(d_tsv, m_tsv)
        print(f"[PASS {order_tag}] {stats}")

    require((out / "normal.priority_plain.exe.out").read_bytes() == (out / "reversed.priority_plain.exe.out").read_bytes(), "stdout mismatch")
    require((out / "normal.dispatch.tsv").read_bytes() == (out / "reversed.dispatch.tsv").read_bytes(), "dispatch.tsv mismatch")
    require((out / "normal.managed.tsv").read_bytes() == (out / "reversed.managed.tsv").read_bytes(), "managed.tsv mismatch")
    print("[PARITY] normal vs reversed stdout, dispatch.tsv, and managed.tsv are byte-identical")

    # 3. Framework refusal matrix (ZERO native downgrade when ANY framework image is present!)
    tampered_core = tamper_pe_timestamp(core, out / "tampered_corelib.dll")
    tampered_rt = tamper_pe_timestamp(rt, out / "tampered_runtime.dll")
    refusals = [
        ("missing-corelib", [rt]),
        ("missing-runtime", [core]),
        ("dup-corelib", [core, core, rt]),
        ("dup-runtime", [core, rt, rt]),
        ("tampered-corelib", [tampered_core, rt]),
        ("tampered-runtime", [core, tampered_rt]),
    ]
    for tag, deps in refusals:
        for h in ("priority_plain.exe", "bcl_audit_host.exe"):
            proc, d_tsv, m_tsv = run_host(args.hosts, h, dll, cases, deps, out, f"refuse_{tag}", expected_rc=1)
            fail_rows = sum(1 for l in proc.stderr.splitlines() if "status=5" in l)
            require(fail_rows == total_rows, f"refuse {tag} ({h}): expected {total_rows} status=5, got {fail_rows}\n{proc.stderr[:1200]}")
            if h == "bcl_audit_host.exe":
                require(m_tsv.read_text(encoding="utf-8").strip() == "", f"refuse {tag}: unexpected managed.tsv events")
                require("\t10084\t" not in d_tsv.read_text(encoding="utf-8"), f"refuse {tag}: downgraded to legacy 10084")
    print(f"[REFUSAL] All {len(refusals)} framework refusal cases cleanly returned 50/50 status=5 with 0 managed events & 0 native downgrades")

    # 4. Mutating / process-terminating Environment APIs cleanly refused (never terminate host!)
    mut_dll, mut_cases = build_mutating_probe(out)
    for tag, deps in (("mut_linked", [core, rt]), ("mut_bare", [])):
        for h in ("priority_plain.exe", "bcl_audit_host.exe"):
            proc, _, m_tsv = run_host(args.hosts, h, mut_dll, mut_cases, deps, out, tag, expected_rc=1)
            fail_rows = sum(1 for l in proc.stderr.splitlines() if "status=5" in l)
            require(fail_rows == 15, f"{tag} ({h}): expected 15 status=5 for Exit/FailFast/SetEnvironmentVariable, got {fail_rows}")
            if h == "bcl_audit_host.exe":
                require(m_tsv.read_text(encoding="utf-8").strip() == "", f"{tag}: unexpected managed events")
    print("[SECURITY] Environment.Exit, FailFast, and SetEnvironmentVariable cleanly refused (status=5, both linked & bare)")

    # 5. Signature & PKT mutation refusals
    sig_dll, sig_cases = build_sig_probe(out)
    sig_rows = sig_cases.read_text(encoding="utf-8").splitlines()
    for h in ("priority_plain.exe", "bcl_audit_host.exe"):
        run_host(args.hosts, h, sig_dll, sig_cases, [core, rt, ext], out, "sig_ok_with_ext", expected_rc=0)

    # Patch get_ProcessorCount sig 03 00 00 08 -> 03 00 00 0a (Int64)
    bad_proc = patch_blob_bytes(sig_dll, out / "bad_proc.dll", b"\x03\x00\x00\x08", b"\x03\x00\x00\x0a")
    bad_proc_tsv = out / "bad_proc.tsv"
    bad_proc_tsv.write_text(sig_rows[0] + "\n", encoding="utf-8")
    # Patch get_TickCount64 sig 03 00 00 0a -> 03 00 00 08 (Int32)
    bad_t64 = patch_blob_bytes(sig_dll, out / "bad_t64.dll", b"\x03\x00\x00\x0a", b"\x03\x00\x00\x08")
    bad_t64_tsv = out / "bad_t64.tsv"
    bad_t64_tsv.write_text(sig_rows[1] + "\n", encoding="utf-8")
    # Patch get_NewLine sig 03 00 00 0e -> 03 00 00 08 (Int32)
    bad_nl = patch_blob_bytes(sig_dll, out / "bad_nl.dll", b"\x03\x00\x00\x0e", b"\x03\x00\x00\x08")
    bad_nl_tsv = out / "bad_nl.tsv"
    bad_nl_tsv.write_text(sig_rows[2] + "\n", encoding="utf-8")
    # Patch PublicKeyToken of System.Runtime
    bad_pkt = patch_blob_bytes(sig_dll, out / "bad_pkt.dll", bytes.fromhex("b03f5f7f11d50a3a"), bytes.fromhex("b03f5f7f11d50a3b"))

    for label, b_dll, b_tsv, exp_fails in (
        ("bad_proc_sig", bad_proc, bad_proc_tsv, 5),
        ("bad_t64_sig", bad_t64, bad_t64_tsv, 5),
        ("bad_nl_sig", bad_nl, bad_nl_tsv, 5),
        ("bad_pkt", bad_pkt, sig_cases, 15),
    ):
        for h in ("priority_plain.exe", "bcl_audit_host.exe"):
            proc, _, m_tsv = run_host(args.hosts, h, b_dll, b_tsv, [core, rt], out, f"refuse_{label}", expected_rc=1)
            fail_rows = sum(1 for l in proc.stderr.splitlines() if "status=5" in l or "status=3" in l)
            require(fail_rows == exp_fails, f"{label} ({h}): expected {exp_fails} refusals, got {fail_rows}\n{proc.stderr[:800]}")
            if h == "bcl_audit_host.exe":
                require(m_tsv.read_text(encoding="utf-8").strip() == "", f"{label}: unexpected managed events")
    print("[MUTATIONS] Wrong signatures (ProcessorCount, TickCount64, NewLine) and wrong PKT cleanly refused")

    # 6. Bare-load Environment17 preservation check
    check_bare_environment17(args.hosts, out)
    print("[BARE-LOAD] Environment17 standalone bare-load (7 methods / 35 rows) PASS on both hosts")

    # 7. Public C ABI v1 lifecycle/recovery/exact-PID host
    if args.context:
        proc = run_cmd([str(args.context), str(dll), str(core), str(rt)])
        require("environment_context: ALL PASS" in proc.stdout, f"unexpected context output: {proc.stdout}")
        print(f"[CONTEXT] {proc.stdout.strip()}")

    print("ALL ENVIRONMENT READONLY CHECKS PASSED")


if __name__ == "__main__":
    main()
