"""TASK-037/038/054: Differential & audit verification for System.Threading.SemaphoreSlim
executed via original .NET 10.0.14 System.Private.CoreLib.dll IL (z812).

Usage:
  python -B tests/compat/bcl_audit/semaphore_slim_linked.py \
      --hosts-dir HOSTS [--baseline-hosts-dir BASE] [--recovery-exe EXE] --out OUT
"""
import argparse
from collections import Counter
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys

INPUTS = (0, 1, -1, -2147483648, 2147483647)
METHODS = (
    "ImmediateAndCounts",
    "ZeroTimeoutAndAsyncImmediate",
    "AsyncFifoSingleAndBatch",
    "AsyncAwaitResume",
    "FullExceptionNoCorrupt",
    "ArgumentErrors",
    "DisposedErrors",
    "PreCanceledToken",
    "GcWaiterRooting",
    "WaitHandleAndTimeouts",
)
PURE_SEMAPHORE_METHODS = set(METHODS) - {"WaitHandleAndTimeouts"}

REFUSAL_CS = """using System;
using System.Threading;
using System.Threading.Tasks;

public static class RefusalEntry
{
    public static int BlockingSyncWait(int x)
    {
        using var sem = new SemaphoreSlim(0, 1);
        sem.Wait();
        return x & 255;
    }

    public static int TimedAsyncWait(int x)
    {
        using var sem = new SemaphoreSlim(0, 1);
        Task<bool> t = sem.WaitAsync(50);
        return t.GetAwaiter().GetResult() ? (x & 255) : -1;
    }

    public static int LiveCancelTokenWait(int x)
    {
        using var cts = new CancellationTokenSource();
        using var sem = new SemaphoreSlim(1, 1);
        return sem.Wait(0, cts.Token) ? (x & 255) : -1;
    }

    public static int LiveCancelTokenWaitAsync(int x)
    {
        using var cts = new CancellationTokenSource();
        using var sem = new SemaphoreSlim(0, 1);
        Task t = sem.WaitAsync(cts.Token);
        return t.IsCompleted ? 1 : (x & 255);
    }
}
"""

BARE_CS = """using System;
using System.Threading;

public static class BareEntry
{
    public static int BareSync(int x)
    {
        using var sem = new SemaphoreSlim(1, 2);
        if (!sem.Wait(0) || sem.Wait(0) || sem.CurrentCount != 0) return -1;
        if (sem.Release(2) != 0 || sem.CurrentCount != 2) return -2;
        try { sem.Release(); return -3; }
        catch (SemaphoreFullException) { }
        return x & 255;
    }

    public static int BareDisposed(int x)
    {
        var sem = new SemaphoreSlim(1, 1);
        sem.Dispose();
        try { sem.Wait(0); return -1; }
        catch (ObjectDisposedException) { }
        return x & 255;
    }
}
"""


def require(cond, msg):
    if not cond:
        raise AssertionError(msg)


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def read_lines(path: Path):
    return path.read_text(encoding="utf-8").splitlines() if path.exists() else []


def build_library(work: Path, name: str, source: str) -> Path:
    proj_dir = work / f"build_{name}"
    proj_dir.mkdir(parents=True, exist_ok=True)
    (proj_dir / f"{name}.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk">\n'
        "  <PropertyGroup>\n"
        "    <OutputType>Library</OutputType>\n"
        "    <TargetFramework>net10.0</TargetFramework>\n"
        "    <Configuration>Release</Configuration>\n"
        "    <Nullable>enable</Nullable>\n"
        "    <Optimize>true</Optimize>\n"
        "    <Deterministic>true</Deterministic>\n"
        "    <DebugType>none</DebugType>\n"
        "  </PropertyGroup>\n"
        "</Project>\n",
        encoding="utf-8",
    )
    (proj_dir / f"{name}.cs").write_text(source, encoding="utf-8")
    subprocess.run(
        ["dotnet", "build", "-c", "Release", "--nologo", "-v", "q", str(proj_dir / f"{name}.csproj")],
        check=True,
    )
    return proj_dir / f"bin/Release/net10.0/{name}.dll"


def run_oracle(work: Path, dll: Path, type_name: str, methods) -> Path:
    runner = work / f"oracle_{type_name}"
    runner.mkdir(parents=True, exist_ok=True)
    (runner / "runner.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk">\n'
        "  <PropertyGroup>\n"
        "    <OutputType>Exe</OutputType>\n"
        "    <TargetFramework>net10.0</TargetFramework>\n"
        "    <Configuration>Release</Configuration>\n"
        "  </PropertyGroup>\n"
        "</Project>\n",
        encoding="utf-8",
    )
    names_lit = ", ".join(f'"{m}"' for m in methods)
    (runner / "Program.cs").write_text(
        "using System;\n"
        "using System.Reflection;\n"
        f'var asm = Assembly.LoadFrom(@"{dll}");\n'
        f'var t = asm.GetType("{type_name}")!;\n'
        "int[] xs = { 0, 1, -1, int.MinValue, int.MaxValue };\n"
        f"string[] names = {{ {names_lit} }};\n"
        "foreach (var name in names)\n"
        "{\n"
        "    var m = t.GetMethod(name, BindingFlags.Public | BindingFlags.Static)!;\n"
        "    var vals = new string[xs.Length];\n"
        "    for (int i = 0; i < xs.Length; i++) vals[i] = ((int)m.Invoke(null, new object[] { xs[i] })!).ToString();\n"
        f'    Console.WriteLine("{type_name}\\t" + name + "\\t" + string.Join("\\t", vals));\n'
        "}\n",
        encoding="utf-8",
    )
    res = subprocess.run(
        ["dotnet", "run", "-c", "Release", "--nologo", "--project", str(runner / "runner.csproj")],
        check=True,
        capture_output=True,
        text=True,
    )
    tsv = work / f"oracle_{type_name}.tsv"
    tsv.write_text(res.stdout, encoding="utf-8")
    lines = res.stdout.strip().splitlines()
    require(len(lines) == len(methods), f"oracle count mismatch: {lines}")
    expected_vals = [str(x & 255) for x in INPUTS]
    for line, name in zip(lines, methods):
        cols = line.split("\t")
        require(cols == [type_name, name, *expected_vals], f"oracle mismatch for {name}: {cols}")
    return tsv


def run_host(exe: Path, deps, dll: Path, cases_tsv: Path, dispatch_path=None, managed_path=None):
    cmd = [str(exe)]
    for d in deps:
        cmd.extend(["--load", str(d)])
    cmd.extend([str(dll), str(cases_tsv)])
    if dispatch_path is not None and managed_path is not None:
        cmd.extend([str(dispatch_path), str(managed_path)])
    return subprocess.run(cmd, capture_output=True, text=True, timeout=180)


def run_dual(hosts_dir: Path, label: str, out: Path, deps, dll: Path, cases_tsv: Path):
    dispatch = out / f"{label}.dispatch.tsv"
    managed = out / f"{label}.managed.tsv"
    require(not dispatch.exists() and not managed.exists(), f"stale audit files for {label}")
    plain = run_host(hosts_dir / "priority_plain.exe", deps, dll, cases_tsv)
    audit = run_host(hosts_dir / "bcl_audit_host.exe", deps, dll, cases_tsv, dispatch, managed)
    (out / f"{label}.plain.out").write_text(plain.stdout, encoding="utf-8")
    (out / f"{label}.plain.err").write_text(plain.stderr, encoding="utf-8")
    (out / f"{label}.audit.out").write_text(audit.stdout, encoding="utf-8")
    (out / f"{label}.audit.err").write_text(audit.stderr, encoding="utf-8")
    require(plain.returncode == audit.returncode, f"{label}: host rc drift {plain.returncode} vs {audit.returncode}")
    require(plain.stdout == audit.stdout, f"{label}: dual-host stdout drift")
    require(plain.stderr == audit.stderr, f"{label}: dual-host stderr drift")
    return audit, dispatch, managed


def patch_il_bytes(src_pe: Path, dst_pe: Path, old_hex: str, new_hex: str) -> Path:
    data = bytearray(src_pe.read_bytes())
    old_b = bytes.fromhex(old_hex)
    new_b = bytes.fromhex(new_hex)
    require(len(old_b) == len(new_b), "patch length mismatch")
    pos = data.find(old_b)
    require(pos != -1, f"pattern not found: {old_hex}")
    require(data.find(old_b, pos + 1) == -1, f"pattern not unique: {old_hex}")
    data[pos : pos + len(old_b)] = new_b
    dst_pe.write_bytes(data)
    return dst_pe


def find_sync_primitive_op(stage_or_repo: Path) -> str:
    plan_h = stage_or_repo / "src/vm/typed/plan.h"
    text = plan_h.read_text(encoding="utf-8")
    start = text.index("enum class Builtin")
    end = text.index("};", start)
    body = text[start:end].split("{", 1)[1]
    val = 0
    for raw in body.splitlines():
        line = raw.split("//", 1)[0].strip()
        if not line:
            continue
        for item in line.split(","):
            item = item.strip()
            if not item:
                continue
            if "=" in item:
                k, v = [p.strip() for p in item.split("=", 1)]
                val = int(v, 0)
            else:
                k = item
            if k == "SyncPrimitive":
                return f"{0x10000 + val:05X}"
            val += 1
    raise AssertionError("Builtin::SyncPrimitive not found in plan.h")


def audit_managed(managed_path: Path, dispatch_path: Path, sync_op: str, caller_sha: str, core_sha: str):
    from linked_events import LinkedFrame, parse_events

    rows = [line.split("\t") for line in managed_path.read_text(encoding="utf-8").splitlines()]
    frames = list(parse_events(rows))
    roots = set()
    for row in rows:
        if row[7].startswith("System.Threading.SemaphoreSlim::") and row[8] == "enter":
            require(row[5] == core_sha, f"unexpected SemaphoreSlim target image: {row}")
            require(row[1] in {caller_sha, core_sha}, f"unexpected caller image: {row}")
            if row[1] == caller_sha:
                roots.add(row[0])
    require(roots == {f"Entry::{name}" for name in METHODS}, f"incomplete SemaphoreSlim roots: {roots}")
    total_lines = len(rows)
    require(frames and total_lines > 0, "empty managed audit stream")

    entered = Counter()
    services = Counter()
    throws = 0
    unwinds = 0

    def walk(node):
        nonlocal throws, unwinds
        if isinstance(node, LinkedFrame):
            target = node.row[7]
            entered[target] += 1
            if node.outcome == "unwind":
                unwinds += 1
            for ch in node.children:
                walk(ch)
        else:
            if node.event == "service":
                services[node.row[7]] += 1
            elif node.event == "throw":
                throws += 1

    for f in frames:
        walk(f)

    required_il = (
        "System.Threading.SemaphoreSlim::.ctor",
        "System.Threading.SemaphoreSlim::.cctor",
        "System.Threading.SemaphoreSlim::get_CurrentCount",
        "System.Threading.SemaphoreSlim::get_AvailableWaitHandle",
        "System.Threading.SemaphoreSlim::Wait",
        "System.Threading.SemaphoreSlim::WaitCore",
        "System.Threading.SemaphoreSlim::WaitUntilCountOrTimeout",
        "System.Threading.SemaphoreSlim::WaitAsync",
        "System.Threading.SemaphoreSlim::WaitAsyncCore",
        "System.Threading.SemaphoreSlim::CreateAndAddAsyncWaiter",
        "System.Threading.SemaphoreSlim::RemoveAsyncWaiter",
        "System.Threading.SemaphoreSlim::Release",
        "System.Threading.SemaphoreSlim::Dispose",
        "System.Threading.SemaphoreSlim::CheckDispose",
        "System.Threading.SemaphoreSlim+TaskNode::.ctor",
        "System.Runtime.CompilerServices.StrongBox`1::.ctor",
        "System.Threading.SemaphoreFullException::.ctor",
        "System.ObjectDisposedException::ThrowIf",
        "System.ThrowHelper::ThrowObjectDisposedException",
        "System.ArgumentOutOfRangeException::.ctor",
        "System.OperationCanceledException::.ctor",
        "System.Threading.Monitor::Enter",
        "System.Threading.Monitor::Exit",
        "System.Math::Min",
        "System.TimeSpan::get_TotalMilliseconds",
        "System.Threading.TimeoutHelper::UpdateTimeOut",
        "System.Threading.CancellationToken::ThrowIfCancellationRequested",
        "System.Threading.CancellationToken::UnsafeRegister",
        "System.Threading.CancellationTokenRegistration::Dispose",
    )
    missing_il = [m for m in required_il if entered[m] == 0]
    require(not missing_il, f"missing CoreLib IL frames: {missing_il}")

    required_svc = (
        "System.Threading.Monitor::TryEnter_FastPath",
        "System.Threading.Monitor::Exit_FastPath",
        "System.Threading.Tasks.Task::FromResult",
        "System.Threading.Tasks.Task::FromCanceled",
        "System.Threading.Tasks.Task`1::TrySetResult",
        "System.SR::GetResourceString",
        "System.GC::SuppressFinalize",
        "System.Threading.ManualResetEvent::.ctor",
        "System.Threading.EventWaitHandle::Reset",
        "System.Threading.EventWaitHandle::Set",
        "System.Threading.WaitHandle::Dispose",
    )
    missing_svc = [s for s in required_svc if services[s] == 0]
    require(not missing_svc, f"missing VM services: {missing_svc}")
    require(throws > 0 and unwinds > 0, f"expected real 0x7a throws/unwinds, got throws={throws} unwinds={unwinds}")

    # Verify ZERO legacy SyncPrimitive native dispatches on all 9 pure SemaphoreSlim methods.
    legacy_pure = 0
    for line in dispatch_path.read_text(encoding="utf-8").splitlines():
        cols = line.split("\t")
        if len(cols) >= 5 and cols[2] == sync_op:
            entry_method = cols[4].split("::", 1)[-1]
            if entry_method in PURE_SEMAPHORE_METHODS:
                legacy_pure += 1
    require(legacy_pure == 0, f"unexpected legacy SyncPrimitive ({sync_op}) dispatches on pure methods: {legacy_pure}")
    return {
        "total_lines": total_lines,
        "roots": len(frames),
        "il_symbols": len(entered),
        "il_enters": sum(entered.values()),
        "services": sum(services.values()),
        "throws": throws,
        "unwinds": unwinds,
        "legacy_pure": legacy_pure,
        "sem_ctor": entered["System.Threading.SemaphoreSlim::.ctor"],
        "sem_wait_async": entered["System.Threading.SemaphoreSlim::WaitAsyncCore"],
        "sem_release": entered["System.Threading.SemaphoreSlim::Release"],
        "sem_dispose": entered["System.Threading.SemaphoreSlim::Dispose"],
        "task_node_ctor": entered["System.Threading.SemaphoreSlim+TaskNode::.ctor"],
        "try_set_result": services["System.Threading.Tasks.Task`1::TrySetResult"],
    }


def main():
    repo_guess = Path(__file__).resolve().parents[3]
    ap = argparse.ArgumentParser()
    ap.add_argument("--hosts-dir", required=True)
    ap.add_argument("--baseline-hosts-dir", default="")
    ap.add_argument("--recovery-exe", default="")
    ap.add_argument("--runtime", default=r"C:\Program Files\dotnet\shared\Microsoft.NETCore.App\10.0.14")
    ap.add_argument("--source", default="")
    ap.add_argument("--stage-root", default=str(repo_guess))
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    require(not any(out.iterdir()), f"expected empty output directory: {out}")
    hosts = Path(args.hosts_dir)
    fx = Path(args.runtime)
    stage = Path(args.stage_root)
    for cand in (
        Path(__file__).resolve().parent,
        repo_guess / "tools/compat/bcl_audit",
        stage / "tools/compat/bcl_audit",
        stage / "tests/compat/bcl_audit",
    ):
        if (cand / "linked_events.py").exists() and str(cand) not in sys.path:
            sys.path.insert(0, str(cand))
    src_path = Path(args.source) if args.source else (Path(__file__).resolve().parent / "SemaphoreSlimCases.cs.in")

    core = fx / "System.Private.CoreLib.dll"
    rt = fx / "System.Runtime.dll"
    th = fx / "System.Threading.dll"
    core_sha = sha256_file(core)
    rt_sha = sha256_file(rt)
    th_sha = sha256_file(th)
    sync_op = find_sync_primitive_op(stage)

    # 1. Build test DLLs & run .NET 10.0.14 oracles.
    cases_dll = build_library(out, "SemaphoreSlimCases", src_path.read_text(encoding="utf-8"))
    refusals_dll = build_library(out, "SemaphoreSlimRefusals", REFUSAL_CS)
    bare_dll = build_library(out, "SemaphoreSlimBare", BARE_CS)
    cases_sha = sha256_file(cases_dll)
    cases_tsv = run_oracle(out, cases_dll, "Entry", METHODS)
    bare_tsv = run_oracle(out, bare_dll, "BareEntry", ("BareSync", "BareDisposed"))

    # Synthetic refusal cases TSV (not run on .NET since BlockingSyncWait blocks forever!).
    refusal_methods = ("BlockingSyncWait", "TimedAsyncWait", "LiveCancelTokenWait", "LiveCancelTokenWaitAsync")
    refusal_tsv = out / "refusals.tsv"
    refusal_tsv.write_text(
        "".join(f"RefusalEntry\t{m}\t0\t1\t255\t0\t255\n" for m in refusal_methods),
        encoding="utf-8",
    )
    single_cases_tsv = out / "single_case.tsv"
    single_cases_tsv.write_text("Entry\tAsyncFifoSingleAndBatch\t0\t1\t255\t0\t255\n", encoding="utf-8")
    imm_tsv = out / "imm_case.tsv"
    imm_tsv.write_text("Entry\tImmediateAndCounts\t0\t1\t255\t0\t255\n", encoding="utf-8")
    waitasync_tsv = out / "waitasync_case.tsv"
    waitasync_tsv.write_text("Entry\tZeroTimeoutAndAsyncImmediate\t0\t1\t255\t0\t255\n", encoding="utf-8")

    # 2. Optional pre-fix baseline reproduction.
    baseline_note = "skipped"
    if args.baseline_hosts_dir:
        base_hosts = Path(args.baseline_hosts_dir)
        base_res, _, base_m = run_dual(base_hosts, "baseline", out, [core, rt, th], cases_dll, cases_tsv)
        require(base_res.returncode != 0, "baseline unexpectedly passed")
        base_sem_events = sum(1 for l in read_lines(base_m) if "SemaphoreSlim" in l)
        require(base_sem_events == 0, f"baseline unexpectedly emitted SemaphoreSlim events: {base_sem_events}")
        baseline_note = f"rc={base_res.returncode}, sem_events=0"

    # 3. Forward & reverse load order dual-host verification.
    fwd_res, fwd_d, fwd_m = run_dual(hosts, "normal", out, [core, rt, th], cases_dll, cases_tsv)
    require(fwd_res.returncode == 0, f"normal failed:\n{fwd_res.stdout}\n{fwd_res.stderr}")
    stats = audit_managed(fwd_m, fwd_d, sync_op, cases_sha, core_sha)

    rev_res, rev_d, rev_m = run_dual(hosts, "reverse", out, [th, rt, core], cases_dll, cases_tsv)
    require(rev_res.returncode == 0, f"reverse failed:\n{rev_res.stdout}\n{rev_res.stderr}")
    require(rev_res.stdout == fwd_res.stdout, "reverse stdout mismatch vs normal")
    audit_managed(rev_m, rev_d, sync_op, cases_sha, core_sha)

    # 4. Bare-load standalone compatibility & bare-load WaitAsync refusal.
    bare_res, _, bare_m = run_dual(hosts, "bare_sync", out, [], bare_dll, bare_tsv)
    require(bare_res.returncode == 0, f"bare sync failed:\n{bare_res.stdout}\n{bare_res.stderr}")
    require(not read_lines(bare_m), "bare sync emitted managed events")

    bare_wa_res, _, bare_wa_m = run_dual(hosts, "bare_waitasync", out, [], cases_dll, waitasync_tsv)
    require(bare_wa_res.returncode != 0 and "status=5" in bare_wa_res.stderr, "bare WaitAsync did not refuse status=5")
    require(not read_lines(bare_wa_m), "bare WaitAsync emitted managed events")

    # 5. Refusal & tamper matrix (missing/duplicate deps + 4 tampered CoreLib IL mutations).
    tamper_dir = out / "tampered"
    tamper_dir.mkdir(exist_ok=True)
    # 5a. SemaphoreSlim::CheckDispose (06004150): replace call ObjectDisposedException::ThrowIf (28 F4 1B 00 06) with pop; pop; nop*3
    t_check = patch_il_bytes(
        core, tamper_dir / "core_check_dispose.dll",
        "027B800D00047B9112000A0228F41B00062A",
        "027B800D00047B9112000A0226260000002A",
    )
    # 5b. SemaphoreSlim::Release(int) (0600414C): remove Monitor::Exit in finally (07 28 3B 3E 00 06 -> 00*6)
    t_rel_exit = patch_il_bytes(
        core, tamper_dir / "core_release_exit.dll",
        "02FE137B810D00046FE53F000626DE0A082C0607283B3E0006DC062A",
        "02FE137B810D00046FE53F000626DE0A082C06000000000000DC062A",
    )
    # 5c. SemaphoreSlim::WaitAsyncCore (06004147): corrupt opcode at entry (02 28 50 41 00 06 -> 02 FF 50 41 00 06)
    t_wa_op = patch_il_bytes(
        core, tamper_dir / "core_waitasync_op.dll",
        "0228504100060F02286C3F00062C07",
        "02FF504100060F02286C3F00062C07",
    )
    # 5d. SemaphoreSlim::CreateAndAddAsyncWaiter (06004148): swap stfld m_asyncHead (7D 82 0D 00 04) -> stfld m_asyncTail
    t_node_f = patch_il_bytes(
        core, tamper_dir / "core_waiter_field.dll",
        "73524100060A027B820D00042D1002067D820D000402067D830D0004",
        "73524100060A027B820D00042D1002067D830D000402067D830D0004",
    )

    refusal_matrix = [
        ("missing_core", [rt, th], 5),
        ("missing_threading", [core, rt], 5),
        ("duplicate_core", [core, core, rt, th], 5),
        ("tamper_check_dispose", [t_check, rt, th], 5),
        ("tamper_release_exit", [t_rel_exit, rt, th], 5),
        ("tamper_wait_async_op", [t_wa_op, rt, th], 3),
        ("tamper_waiter_field", [t_node_f, rt, th], 5),
    ]
    for label, deps, expected_status in refusal_matrix:
        res, _, mpath = run_dual(hosts, f"ref_{label}", out, deps, cases_dll, single_cases_tsv)
        require(res.returncode != 0, f"{label} unexpectedly succeeded")
        hits = res.stderr.count(f"status={expected_status}")
        require(hits == 5, f"{label} expected 5 status={expected_status} rows, got {hits}:\n{res.stderr}")
        sem_ev = sum(1 for l in read_lines(mpath) if "SemaphoreSlim" in l)
        require(sem_ev == 0, f"{label} leaked {sem_ev} SemaphoreSlim events")

    # 6. Out-of-scope runtime refusals (blocking Wait, timed WaitAsync, live non-empty CancellationToken).
    oos_res, _, _ = run_dual(hosts, "ref_out_of_scope", out, [core, rt, th], refusals_dll, refusal_tsv)
    require(oos_res.returncode != 0, "out_of_scope unexpectedly succeeded")
    require(oos_res.stderr.count("status=5") == 20, f"expected 20 out-of-scope status=5 rows:\n{oos_res.stderr}")

    # 7. Live semantic IL mutation proof: Release() ldc.i4.1 (17) -> ldc.i4.2 (18) changes runtime result!
    t_live = patch_il_bytes(
        core, tamper_dir / "core_live_release2.dll",
        "0217284C4100062A",
        "0218284C4100062A",
    )
    # The mixed method also binds CancellationToken.None, whose provider requires an authentic
    # CoreLib digest. Check that boundary separately from the isolated Release() semantic probe.
    mixed, _, mixed_path = run_dual(hosts, "ref_mixed_provider", out, [t_live, rt, th], cases_dll, imm_tsv)
    require(mixed.returncode != 0 and mixed.stderr.count("status=5") == len(INPUTS) and
            mixed.stderr.count("unverified runtime service provider") == len(INPUTS),
            f"mixed provider did not reject the changed image:\n{mixed.stderr}")
    require(not read_lines(mixed_path), "mixed provider emitted events before refusal")

    release_tsv = run_oracle(out, cases_dll, "ReleaseProbe", ("ReleaseAndCount",))

    def check_release(label, image):
        from linked_events import parse_events
        res, _, trace = run_dual(hosts, label, out, [image, rt, th], cases_dll, release_tsv)
        frames = parse_events([line.split("\t") for line in read_lines(trace)])
        digest = sha256_file(image)
        calls = [frame for frame in frames if frame.row[7] == "System.Threading.SemaphoreSlim::Release"]
        require(len(calls) == len(INPUTS) and all(
            frame.row[0] == "ReleaseProbe::ReleaseAndCount" and frame.row[1] == cases_sha and
            frame.row[5] == digest and frame.outcome == "return" for frame in calls
        ), f"{label} did not execute Release() from the supplied CoreLib:\n{res.stderr}")
        return res

    ordinary = check_release("release_control", core)
    require(ordinary.returncode == 0, f"unmodified Release() failed:\n{ordinary.stderr}")
    live_res = check_release("live_mutation_release", t_live)
    require(live_res.returncode != 0, "live Release() IL mutation unexpectedly passed")
    require(live_res.stderr.count("actual=-5 status=0") == 5,
            f"live IL mutation did not produce expected actual=-5 status=0:\n{live_res.stderr}")

    restored_release = check_release("release_restored", core)
    require(restored_release.returncode == 0 and restored_release.stdout == ordinary.stdout,
            "Release() did not recover after the live mutation")

    # 8. Restored authentic recovery & zero runtime drift check.
    rest_res, rest_d, rest_m = run_dual(hosts, "restored", out, [core, rt, th], cases_dll, cases_tsv)
    require(rest_res.returncode == 0 and rest_res.stdout == fwd_res.stdout, "restored mismatch vs normal")
    audit_managed(rest_m, rest_d, sync_op, cases_sha, core_sha)
    require(sha256_file(core) == core_sha and sha256_file(rt) == rt_sha and sha256_file(th) == th_sha,
            "framework DLL drift detected")

    # 9. Optional C11 public C ABI same-context recovery test.
    recovery_note = "skipped"
    if args.recovery_exe:
        rec = subprocess.run(
            [args.recovery_exe, str(core), str(rt), str(th), str(t_check), str(cases_dll), str(refusals_dll)],
            check=True, capture_output=True, text=True, timeout=120,
        )
        require("PASS semaphore_slim_recovery" in rec.stdout, f"recovery failed: {rec.stdout}\n{rec.stderr}")
        recovery_note = rec.stdout.strip()

    print(
        f"PASS semaphore_slim_linked: 10/10 methods (50/50 rows) fwd+rev+restored dual-host byte-identical, "
        f"sync_op={sync_op} legacy_pure={stats['legacy_pure']}, "
        f"managed={stats['total_lines']} ({stats['roots']} roots, {stats['il_symbols']} IL symbols, "
        f"{stats['il_enters']} enters, {stats['services']} services, {stats['throws']} throws, {stats['unwinds']} unwinds, "
        f"ctors={stats['sem_ctor']}, wait_async={stats['sem_wait_async']}, release={stats['sem_release']}, "
        f"dispose={stats['sem_dispose']}, task_nodes={stats['task_node_ctor']}, try_set={stats['try_set_result']}), "
        f"bare=PASS, refusals=7/7+20/20 oos, mixed_provider=5/5, live_mutation=5/5(-5), baseline=({baseline_note}), recovery=({recovery_note})"
    )


if __name__ == "__main__":
    main()
