"""TASK-035/054: Dual-host differential, CoreLib IL audit, refusal & recovery suite for WeakReference and WeakReference<T>.

python -B weak_reference_linked.py --hosts BIN_DIR --runtime FX_DIR --out OUT_DIR [--recovery RECOVERY_EXE]
"""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
SDK = "10.0.403"
RUNTIME = "10.0.14"
INPUTS = (0, 1, -1, -(2 ** 31), 2 ** 31 - 1)
CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
RUNTIME_SHA = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"

MASKS = {
    "UntypedLifecycle": 15,
    "UntypedSetTarget": 31,
    "MultipleRefsSameObject": 7,
    "UntypedNullReceiver": 15,
    "TypedLifecycle": 15,
    "TypedNullReceiver": 3,
    "TypedStringTargets": 31,
    "TypedArrayTargets": 31,
    "TypedNestedAndDelegate": 15,
    "ShortVsLongFinalizer": 63,
    "SuppressedFinalizer": 1,
    "FinalizedWrapperSetTarget": 15,
    "GcHeapIntegrityStress": 31,
    "RecoveryControl": 77,
    "PureControl": 123,
}

# Exact .NET 10.0.14 CoreLib MethodDef tokens for WeakReference & WeakReference<T>.
ENTRY_TOKENS = {
    "06002B16": "System.WeakReference::.ctor",
    "06002B17": "System.WeakReference::.ctor",
    "06002B1A": "System.WeakReference::get_TrackResurrection",
    "06002B1E": "System.WeakReference::get_IsAlive",
    "06002B1F": "System.WeakReference::get_Target",
    "06002B20": "System.WeakReference::set_Target",
    "06002B22": "System.WeakReference`1::.ctor",
    "06002B23": "System.WeakReference`1::.ctor",
    "06002B25": "System.WeakReference`1::TryGetTarget",
    "06002B29": "System.WeakReference`1::SetTarget",
}

INTERNAL_TOKENS = {
    "06002B1B": "System.WeakReference::Create",
    "06002B1C": "System.WeakReference::IsTrackResurrection",
    "06002B1D": "System.WeakReference::get_WeakHandle",
    "06002B28": "System.WeakReference`1::Create",
    "06002B2A": "System.WeakReference`1::get_Target",
    "060006ED": "System.Object::.ctor",
    "060005E0": "System.GC::KeepAlive",
    "06007AA2": "System.Runtime.InteropServices.GCHandle::InternalAlloc",
    "06007AAA": "System.Runtime.InteropServices.GCHandle::InternalGet",
    "06000382": "System.ComAwareWeakReference+ComInfo::FromObject",
    "06000370": "System.ComAwareWeakReference::PossiblyComObject",
    "0600037F": "System.ComAwareWeakReference::PossiblyComWrappersObject",
    "06002247": "System.SR::get_InvalidOperation_HandleIsNotInitialized",
}

SERVICE_TOKENS = {
    "06007AA3": "System.Runtime.InteropServices.GCHandle::_InternalAlloc",
    "06007AAB": "System.Runtime.InteropServices.GCHandle::InternalSet",
    "06008361": "System.Runtime.CompilerServices.Unsafe::As",
    "06001F56": "System.SR::GetResourceString",
    "060018C5": "System.InvalidOperationException::.ctor",
}

# Exact byte patterns inside CoreLib 10.0.14 for 7 tamper-refusal tests (zero fallback to native).
TAMPER_PATTERNS = {
    "wr_ctor1_bad_arg": (bytes.fromhex("02031628172B00062A"), 0, 0x05, "UntypedLifecycle", 3),
    "wr_ctor1_bad_op": (bytes.fromhex("02031628172B00062A"), 2, 0x1A, "UntypedLifecycle", 5),
    "wr_isalive_bad_op": (bytes.fromhex("02281D2B00060A062D02162A0628AA7A000614FE030228E00500062A"), 10, 0x1A, "UntypedLifecycle", 5),
    "wr_gettarget_bad_op": (bytes.fromhex("027BA207000417D3665F0A062D02142A0618D35F2C1E"), 6, 0x1A, "UntypedLifecycle", 5),
    "wr_settarget_bad_fld": (bytes.fromhex("027BA207000417D3665F0A062D0B284722000673C51800067A"), 1, 0x7E, "UntypedSetTarget", 5),
    "wr1_tryget_bad_op": (bytes.fromhex("0228E00E000A0A0306810400001B068C0400001B14FE032A"), 20, 0x1A, "TypedLifecycle", 5),
    "wr1_settarget_bad_fld": (bytes.fromhex("027BE20E000A17D3665F0A062D0B284722000673C51800067A"), 1, 0x7E, "TypedLifecycle", 5),
}

# Semantic CoreLib IL mutation proving live IL execution (flipping WeakReference..ctor(object) false->true flips TrackResurrection).
SEMANTIC_MUTATION = (bytes.fromhex("02031628172B00062A"), 2, 0x17)


def require(cond, msg):
    if not cond:
        raise RuntimeError(msg)


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run_cmd(cmd, cwd, expect=0, env_extra=None):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    env.update(DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1", DOTNET_CLI_UI_LANGUAGE="en")
    if env_extra:
        env.update(env_extra)
    proc = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, timeout=180)
    if proc.returncode != expect:
        raise RuntimeError(
            f"{cmd[0]} rc={proc.returncode} (expected {expect})\n"
            + proc.stdout.decode("utf-8", errors="replace")
            + proc.stderr.decode("utf-8", errors="replace")
        )
    return proc.stdout, proc.stderr


def compile_and_oracle(runtime_dir, out):
    sdk_root = runtime_dir.parents[2]
    dotnet = sdk_root / "dotnet.exe"
    csc = sdk_root / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    ref_dir = sdk_root / "packs/Microsoft.NETCore.App.Ref" / RUNTIME / "ref/net10.0"
    source = HERE / "WeakReferenceCases.cs"
    dll = out / "WeakReferenceCases.dll"
    refs = [f"/r:{p}" for p in sorted(ref_dir.glob("*.dll"))]
    run_cmd([str(dotnet), str(csc), "/nologo", "/deterministic", "/optimize+", "/nostdlib+",
             "/warnaserror+", "/langversion:14", "/target:exe", f"/out:{dll}", *refs, str(source)], out)
    cfg = {"runtimeOptions": {"tfm": "net10.0",
                              "framework": {"name": "Microsoft.NETCore.App", "version": RUNTIME}}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")

    out1, err1 = run_cmd([str(dotnet), "exec", "--fx-version", RUNTIME, str(dll)], out,
                         env_extra={"DOTNET_TieredCompilation": "1"})
    out0, err0 = run_cmd([str(dotnet), "exec", "--fx-version", RUNTIME, str(dll)], out,
                         env_extra={"DOTNET_TieredCompilation": "0"})
    require(not err1 and not err0 and out1 == out0, "reference tiered=0/1 disagreement")

    rows = out1.decode("ascii").splitlines()
    expected_rows = [
        f"WeakReferenceCases\t{name}\t" + "\t".join(str(x ^ mask) for x in INPUTS)
        for name, mask in MASKS.items()
    ]
    require(rows == expected_rows, f"unexpected .NET 10.0.14 oracle rows:\n{rows}")
    cases_tsv = out / "cases.tsv"
    cases_tsv.write_text("\n".join(rows) + "\n", encoding="ascii")
    print(f"WeakReferenceCases.dll SHA256 {sha256(dll)}", flush=True)
    print(f".NET {RUNTIME} oracle matched {len(rows) * len(INPUTS)} observations (tiered=1 & 0)", flush=True)
    return dll, cases_tsv


def run_dual_host(hosts, label, loads, dll, cases_tsv, out, expect=0):
    plain = hosts / "priority_plain.exe"
    audit = hosts / "bcl_audit_host.exe"
    load_args = []
    for p in loads:
        load_args.extend(["--load", str(p)])
    dispatch = out / f"{label}.dispatch.tsv"
    managed = out / f"{label}.managed.tsv"

    p_out, p_err = run_cmd([str(plain), *load_args, str(dll), str(cases_tsv)], out, expect=expect)
    a_out, a_err = run_cmd([str(audit), *load_args, str(dll), str(cases_tsv), str(dispatch), str(managed)],
                           out, expect=expect)
    p_log = p_out + p_err
    a_log = a_out + a_err
    (out / f"{label}.plain.log").write_bytes(p_log)
    (out / f"{label}.audit.log").write_bytes(a_log)
    require(p_log == a_log, f"{label}: priority_plain vs bcl_audit_host disagreement")
    require(b"sentinel overwritten" not in p_log, f"{label}: sentinel overwritten")
    return p_log.decode("utf-8", errors="replace"), dispatch, managed


def audit_linked_trace(dispatch_path, managed_path, label):
    # 1. Verify ZERO legacy native RootOperation (1010D) weak-ref ops (07..0C).
    # Op 0D = GC.GetGeneration(WeakReference) is allowed (not a WeakReference member).
    legacy_weak_ops = {"00000007", "00000008", "00000009", "0000000A", "0000000B", "0000000C"}
    native_weak = []
    for line in dispatch_path.read_text(encoding="utf-8").splitlines():
        cols = line.split("\t")
        if len(cols) >= 4 and cols[2] == "1010D" and cols[3] in legacy_weak_ops:
            native_weak.append(line)
    require(not native_weak, f"{label}: unexpected legacy 1010D weak-ref calls: {native_weak[:5]}")

    # 2. Parse managed.tsv and check stack balance, entries, internals, services, throws, and null-receiver silence.
    events = [line.split("\t") for line in managed_path.read_text(encoding="utf-8").splitlines() if line]
    require(len(events) > 0, f"{label}: empty managed.tsv")

    stacks = {}
    weak_depth = Counter()
    seen_entries = Counter()
    seen_internals = Counter()
    seen_services = Counter()
    seen_throws = Counter()
    seen_unwinds = Counter()
    null_receiver_events = []

    for row in events:
        require(len(row) == 9, f"{label}: malformed managed row {row}")
        entry, src_sha, caller_tok, il_off, operand, dst_sha, callee_tok, fullname, kind = row
        require(dst_sha == CORE_SHA, f"{label}: unexpected target sha {dst_sha}")
        if entry in ("WeakReferenceCases::UntypedNullReceiver", "WeakReferenceCases::TypedNullReceiver") and (
            callee_tok in ENTRY_TOKENS or weak_depth[entry] > 0
        ):
            null_receiver_events.append(row)
        stk = stacks.setdefault(entry, [])
        if kind == "enter":
            stk.append((callee_tok, fullname))
            if callee_tok in ENTRY_TOKENS:
                require(fullname == ENTRY_TOKENS[callee_tok], f"name mismatch {callee_tok} {fullname}")
                seen_entries[callee_tok] += 1
                weak_depth[entry] += 1
            elif weak_depth[entry] > 0:
                require(callee_tok in INTERNAL_TOKENS and fullname == INTERNAL_TOKENS[callee_tok],
                        f"{label}: unexpected enter inside WeakReference subtree: {callee_tok} {fullname}")
                seen_internals[callee_tok] += 1
                weak_depth[entry] += 1
        elif kind in ("return", "unwind"):
            require(stk and stk[-1] == (callee_tok, fullname),
                    f"{label}: unbalanced {kind} for {callee_tok} {fullname}; top={stk[-1] if stk else None}")
            stk.pop()
            if weak_depth[entry] > 0:
                weak_depth[entry] -= 1
                if kind == "unwind":
                    seen_unwinds[callee_tok] += 1
        elif kind == "service":
            if weak_depth[entry] > 0:
                require(callee_tok in SERVICE_TOKENS and fullname == SERVICE_TOKENS[callee_tok],
                        f"{label}: unexpected service inside WeakReference subtree: {callee_tok} {fullname}")
                seen_services[callee_tok] += 1
        elif kind == "throw":
            if weak_depth[entry] > 0:
                seen_throws[(entry, callee_tok, fullname)] += 1
        else:
            raise RuntimeError(f"{label}: unknown event kind {kind}")

    require(all(not s for s in stacks.values()), f"{label}: unclosed frames remaining")
    require(all(d == 0 for d in weak_depth.values()), f"{label}: unclosed weak frames remaining")
    require(not null_receiver_events, f"{label}: null callvirt entered CoreLib IL: {null_receiver_events[:3]}")

    missing_entries = set(ENTRY_TOKENS) - set(seen_entries)
    require(not missing_entries, f"{label}: missing CoreLib entry tokens {missing_entries}")
    missing_internals = set(INTERNAL_TOKENS) - set(seen_internals)
    require(not missing_internals, f"{label}: missing CoreLib internal tokens {missing_internals}")
    missing_services = set(SERVICE_TOKENS) - set(seen_services)
    require(not missing_services, f"{label}: missing VM service tokens {missing_services}")

    # Verify exact 5 throws each on finalized WeakReference.set_Target and WeakReference<T>.SetTarget.
    require(seen_throws[("WeakReferenceCases::FinalizedWrapperSetTarget", "06002B20", "System.WeakReference::set_Target")] == 5,
            f"{label}: missing 5 set_Target throws: {seen_throws}")
    require(seen_throws[("WeakReferenceCases::FinalizedWrapperSetTarget", "06002B29", "System.WeakReference`1::SetTarget")] == 5,
            f"{label}: missing 5 SetTarget throws: {seen_throws}")
    require(seen_unwinds["06002B20"] == 5 and seen_unwinds["06002B29"] == 5,
            f"{label}: missing unwinds: {seen_unwinds}")

    print(
        f"[{label}] AUDIT OK: {len(events)} balanced managed events, "
        f"10/10 CoreLib entries ({sum(seen_entries.values())} calls), "
        f"13/13 internal callees ({sum(seen_internals.values())} calls), "
        f"5/5 VM services ({sum(seen_services.values())} calls), "
        f"10 real throws/unwinds, 0 legacy 1010D weak calls, 0 null-callvirt enters",
        flush=True,
    )
    return len(events), sum(seen_entries.values())


def run_tamper_controls(hosts, runtime_dll, core_dll, dll, out):
    core_bytes = core_dll.read_bytes()
    for name, (pat, offset, replacement, method, expected_status) in TAMPER_PATTERNS.items():
        require(core_bytes.count(pat) == 1, f"tamper pattern {name} not unique in CoreLib")
        pos = core_bytes.index(pat)
        mutated = bytearray(core_bytes)
        require(mutated[pos + offset] != replacement, f"tamper {name} no-op")
        mutated[pos + offset] = replacement
        bad_core = out / f"tamper_{name}_CoreLib.dll"
        bad_core.write_bytes(mutated)

        single_tsv = out / f"tamper_{name}.tsv"
        mask = MASKS[method]
        single_tsv.write_text(
            f"WeakReferenceCases\t{method}\t" + "\t".join(str(x ^ mask) for x in INPUTS) + "\n",
            encoding="ascii",
        )
        log, dispatch, managed = run_dual_host(
            hosts, f"tamper_{name}", [runtime_dll, bad_core], dll, single_tsv, out, expect=1
        )
        require(log.count(f"status={expected_status}") == 5,
                f"tamper {name}: expected 5x status={expected_status}, got:\n{log}")
        require(not managed.read_text(encoding="utf-8").strip(), f"tamper {name}: managed IL executed!")
        require(not dispatch.read_text(encoding="utf-8").strip(), f"tamper {name}: native fallback executed!")
        print(f"[tamper_{name}] REFUSED cleanly (5/5 status={expected_status}, 0 managed, 0 native fallback)", flush=True)

    # Live semantic CoreLib IL mutation: flip ldc.i4.0 -> ldc.i4.1 in WeakReference..ctor(object).
    # CreateEphemeralUntyped asserts w.TrackResurrection == false and throws InvalidOperationException (status=6)!
    pat, offset, replacement = SEMANTIC_MUTATION
    require(core_bytes.count(pat) == 1, "semantic mutation pattern not unique")
    pos = core_bytes.index(pat)
    mutated = bytearray(core_bytes)
    mutated[pos + offset] = replacement
    sem_core = out / "semantic_mut_CoreLib.dll"
    sem_core.write_bytes(mutated)
    sem_tsv = out / "semantic_mut.tsv"
    sem_tsv.write_text(
        "WeakReferenceCases\tUntypedLifecycle\t" + "\t".join(str(x ^ MASKS["UntypedLifecycle"]) for x in INPUTS) + "\n",
        encoding="ascii",
    )
    log, _, managed = run_dual_host(hosts, "semantic_mut", [runtime_dll, sem_core], dll, sem_tsv, out, expect=1)
    require(log.count("status=6") == 5 and "InvalidOperationException" in log,
            f"semantic mutation did not observe flipped CoreLib TrackResurrection:\n{log}")
    require(len(managed.read_text(encoding="utf-8").splitlines()) > 0, "semantic mutation emitted no CoreLib IL events")
    print("[semantic_mut_ctor1] OBSERVED real CoreLib IL behavior change (5/5 status=6 InvalidOperationException)", flush=True)

    return out / "tamper_wr_ctor1_bad_op_CoreLib.dll"


def run_bare_load(hosts, dll, out):
    # All methods except FinalizedWrapperSetTarget (which checks CoreLib SR message) must pass bare-load.
    bare_names = [n for n in MASKS if n != "FinalizedWrapperSetTarget"]
    bare_tsv = out / "bare.tsv"
    bare_tsv.write_text(
        "".join(
            f"WeakReferenceCases\t{name}\t" + "\t".join(str(x ^ MASKS[name]) for x in INPUTS) + "\n"
            for name in bare_names
        ),
        encoding="ascii",
    )
    log, _, managed = run_dual_host(hosts, "bare", [], dll, bare_tsv, out, expect=0)
    require(f"methods={len(bare_names)} rows={len(bare_names) * 5} exceptions=0" in log, "bare counts")
    require(not managed.read_text(encoding="utf-8").strip(), "bare-load should emit 0 managed events")
    print(f"[bare] PASS {len(bare_names)}/{len(bare_names)} methods ({len(bare_names) * 5} rows, 0 managed)", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--recovery", type=Path)
    args = parser.parse_args()

    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    hosts = args.hosts.resolve(strict=True)
    runtime_dir = args.runtime.resolve(strict=True)
    runtime_dll = runtime_dir / "System.Runtime.dll"
    core_dll = runtime_dir / "System.Private.CoreLib.dll"
    require(sha256(runtime_dll) == RUNTIME_SHA, "System.Runtime.dll SHA mismatch")
    require(sha256(core_dll) == CORE_SHA, "System.Private.CoreLib.dll SHA mismatch")

    dll, cases_tsv = compile_and_oracle(runtime_dir, out)

    # 1. Forward load order (Runtime, CoreLib)
    log_fwd, d_fwd, m_fwd = run_dual_host(hosts, "forward", [runtime_dll, core_dll], dll, cases_tsv, out, expect=0)
    require(f"methods={len(MASKS)} rows={len(MASKS) * 5} exceptions=0" in log_fwd, "forward counts")
    n_fwd, e_fwd = audit_linked_trace(d_fwd, m_fwd, "forward")

    # 2. Reverse load order (CoreLib, Runtime)
    log_rev, d_rev, m_rev = run_dual_host(hosts, "reverse", [core_dll, runtime_dll], dll, cases_tsv, out, expect=0)
    require(log_rev == log_fwd, "reverse load log mismatch")
    n_rev, e_rev = audit_linked_trace(d_rev, m_rev, "reverse")
    require((n_fwd, e_fwd) == (n_rev, e_rev), "forward vs reverse event count mismatch")

    # 3. Bare-load standalone compatibility
    run_bare_load(hosts, dll, out)

    # 4. 6 tampered CoreLib refusal controls (zero fallback to native!)
    sample_tampered = run_tamper_controls(hosts, runtime_dll, core_dll, dll, out)

    # 5. Same-context C ABI recovery probe
    if args.recovery:
        out_rec, err_rec = run_cmd(
            [str(args.recovery.resolve(strict=True)), str(runtime_dll), str(core_dll), str(sample_tampered), str(dll)],
            out,
            expect=0,
        )
        require(not err_rec, f"recovery stderr: {err_rec}")
        print(out_rec.decode("utf-8").strip(), flush=True)

    print("ALL weak_reference_linked.py CHECKS PASSED", flush=True)


if __name__ == "__main__":
    main()
