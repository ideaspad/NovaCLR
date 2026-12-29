"""Differential, audit, GC, refusal, tamper, bare-load, and recovery suite for Queue<T> (z791).

Verifies System.Collections.Generic.Queue<int>, Queue<string>, and Queue<object>
against pinned .NET 10.0.14 CoreLib IL through both priority_plain and bcl_audit_host.
"""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"))
from linked_events import parse_events

CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
COLLECTIONS_SHA = "78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d"
RUNTIME_SHA = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"

ALL_METHODS = (
    "IntBasic", "IntWrapAndGrow", "IntExceptions",
    "StringBasic", "StringWrapClearGc", "StringExceptions",
    "ObjectBasicAndWrap", "ObjectSlotClearGc", "ObjectExceptions",
)


def require(cond, msg):
    if not cond:
        raise AssertionError(msg)


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run_host(host: Path, dll: Path, spec: Path, traces: list[Path], deps: list[Path]):
    cmd = [str(host)]
    for d in deps:
        cmd.extend(["--load", str(d)])
    cmd.extend([str(dll), str(spec), *(str(t) for t in traces)])
    return subprocess.run(cmd, capture_output=True, text=True, timeout=120)


def filter_oracle(oracle_lines: list[str], names: set[str], dst: Path):
    selected = [ln for ln in oracle_lines if ln.split("\t")[1] in names]
    require(len(selected) == len(names), f"missing oracle entries for {names}")
    dst.write_text("\n".join(selected) + "\n", encoding="ascii")


def check_positive(hosts: Path, fx: Path, dll: Path, oracle_path: Path, out: Path, label: str, deps: list[Path]):
    plain = hosts / "priority_plain.exe"
    audit = hosts / "bcl_audit_host.exe"

    p_plain = run_host(plain, dll, oracle_path, [], deps)
    require(p_plain.returncode == 0, f"{label} priority_plain failed (rc={p_plain.returncode}):\n{p_plain.stdout}\n{p_plain.stderr}")
    for m in ALL_METHODS:
        require(f"PASS Entry::{m} 5" in p_plain.stdout, f"{label} plain missing PASS {m}")

    dispatch_path = out / f"{label}.dispatch.tsv"
    managed_path = out / f"{label}.managed.tsv"
    p_audit = run_host(audit, dll, oracle_path, [dispatch_path, managed_path], deps)
    require(p_audit.returncode == 0, f"{label} bcl_audit_host failed (rc={p_audit.returncode}):\n{p_audit.stdout}\n{p_audit.stderr}")
    require(p_plain.stdout == p_audit.stdout and p_plain.stderr == p_audit.stderr,
            f"{label}: plain vs audit host output discrepancy")

    trace = [ln.split("\t") for ln in dispatch_path.read_text(encoding="utf-8").splitlines() if ln.strip()]
    raw_managed = [ln.split("\t") for ln in managed_path.read_text(encoding="utf-8").splitlines() if ln.strip()]
    # Validate complete well-nested enter/return/throw/unwind/service tree via NovaCLR's linked_events parser!
    frames = list(parse_events(
        raw_managed,
        virtual_calls=(
            (CORE_SHA, "0600A2DB", "IL_004C", "060006F0", CORE_SHA, "06000984", "System.String::Equals"),
        ),
    ))
    all_events = [e for f in frames for e in f.events()]

    # Zero native IntList/Queue (100B8) fallbacks anywhere in QueueMigration!
    native_hits = [r for r in trace if len(r) >= 4 and r[2] == "100B8"]
    require(not native_hits, f"{label}: unexpected native 100B8 hits: {native_hits[:5]}")

    # Verify all linked callee events originate from pinned CoreLib digest
    callee_tokens = {e.row[6] for e in all_events}
    callee_names = {e.row[7] for e in all_events}
    require(all(e.row[5] == CORE_SHA for e in all_events),
            f"{label}: linked callee not from pinned CoreLib")

    # Every single one of the 20 Queue<T> methods/helpers must appear in CoreLib IL audit!
    required_queue_tokens = {
        "0600A493",  # .ctor()
        "0600A494",  # .ctor(int)
        "0600A496",  # get_Count
        "0600A497",  # get_Capacity
        "0600A49A",  # Clear
        "0600A49B",  # CopyTo
        "0600A49D",  # Enqueue
        "0600A4A1",  # Dequeue
        "0600A4A2",  # TryDequeue
        "0600A4A3",  # Peek
        "0600A4A4",  # TryPeek
        "0600A4A5",  # Contains
        "0600A4A6",  # ToArray
        "0600A4A7",  # SetCapacity
        "0600A4A8",  # MoveNext
        "0600A4A9",  # ThrowForEmptyQueue
        "0600A4AA",  # TrimExcess()
        "0600A4AB",  # TrimExcess(int)
        "0600A4AC",  # EnsureCapacity
        "0600A4AD",  # Grow
    }
    missing_q = required_queue_tokens - callee_tokens
    require(not missing_q, f"{label}: missing Queue<T> CoreLib tokens: {sorted(missing_q)}")

    # Verify real CoreLib helper chains:
    required_helpers = {
        "System.Array::Empty",
        "System.Array::Copy",
        "System.Array::Clear",
        "System.Array::IndexOf",
        "System.Math::Max",
        "System.Math::Min",
        "System.SpanHelpers::Memmove",
        "System.Buffer::BulkMoveWithWriteBarrier",
        "System.SpanHelpers::ClearWithReferences",
        "System.Runtime.CompilerServices.RuntimeHelpers::IsReferenceOrContainsReferences",
        "System.Collections.Generic.EqualityComparer`1::IndexOf",
        "System.Collections.Generic.StringEqualityComparer::Equals",
        "System.Collections.Generic.ObjectEqualityComparer`1::IndexOf",
        "System.String::Equals",
        "System.Object::Equals",
        "System.SR::get_InvalidOperation_EmptyQueue",
        "System.ArgumentOutOfRangeException::ThrowIfNegative",
        "System.ArgumentOutOfRangeException::ThrowNegative",
        "System.ArgumentOutOfRangeException::ThrowIfLessThan",
        "System.ArgumentOutOfRangeException::ThrowLess",
        "System.ArgumentNullException::ThrowIfNull",
        "System.ThrowHelper::ThrowArgumentOutOfRangeException",
        "System.ThrowHelper::ThrowArgumentException",
    }
    missing_h = required_helpers - callee_names
    require(not missing_h, f"{label}: missing CoreLib helper events: {sorted(missing_h)}")

    # Verify wrapped 2x Array.Copy inside SetCapacity during IntWrapAndGrow, StringWrapClearGc, ObjectBasicAndWrap!
    for entry_name in ("Entry::IntWrapAndGrow", "Entry::StringWrapClearGc", "Entry::ObjectBasicAndWrap"):
        setcap_copies = [
            e for e in all_events
            if e.row[0] == entry_name and e.row[2] == "0600A4A7" and e.row[6] == "0600027F" and e.event == "enter"
        ]
        require(len(setcap_copies) >= 10, f"{label}: expected >=10 SetCapacity Array.Copy enters in {entry_name}, got {len(setcap_copies)}")

    # Verify wrapped 2x Array.Clear -> ClearWithReferences in StringWrapClearGc & ObjectSlotClearGc!
    for entry_name in ("Entry::StringWrapClearGc", "Entry::ObjectSlotClearGc"):
        clear_refs = [
            e for e in all_events
            if e.row[0] == entry_name and e.row[7] == "System.SpanHelpers::ClearWithReferences" and e.event == "enter"
        ]
        require(len(clear_refs) >= 15, f"{label}: expected >=15 ClearWithReferences enters in {entry_name}, got {len(clear_refs)}")

    # Verify throw/unwind events occur for ThrowForEmptyQueue, ThrowNegative, ThrowLess
    throws = {(e.row[0], e.row[7]) for e in all_events if e.event == "throw"}
    require(("Entry::IntExceptions", "System.Collections.Generic.Queue`1::ThrowForEmptyQueue") in throws,
            f"{label}: missing ThrowForEmptyQueue throw event")
    require(("Entry::IntExceptions", "System.ArgumentOutOfRangeException::ThrowNegative") in throws,
            f"{label}: missing ThrowNegative throw event")
    require(("Entry::IntExceptions", "System.ArgumentOutOfRangeException::ThrowLess") in throws,
            f"{label}: missing ThrowLess throw event")

    print(f"PASS {label}: 9/9 methods (45/45 rows), 0 native 100B8 hits, {len(frames)} top frames, {len(all_events)} CoreLib events")


def check_refusal(hosts: Path, dll: Path, spec: Path, out: Path, label: str, deps: list[Path], expected_methods: int):
    for host_name in ("priority_plain.exe", "bcl_audit_host.exe"):
        is_audit = "audit" in host_name
        disp = out / f"refuse_{label}.dispatch.tsv"
        mng = out / f"refuse_{label}.managed.tsv"
        traces = [disp, mng] if is_audit else []
        p = run_host(hosts / host_name, dll, spec, traces, deps)
        require(p.returncode != 0, f"refusal {label} ({host_name}) unexpectedly succeeded!")
        combined = p.stdout + "\n" + p.stderr
        require("PASS Entry::" not in combined, f"refusal {label} ({host_name}) had unexpected PASS:\n{combined}")
        status_hits = combined.count("status=5") + combined.count("status=4") + combined.count("status=3")
        require(status_hits == expected_methods * 5,
                f"refusal {label} ({host_name}): expected {expected_methods * 5} failure statuses, got {status_hits}\n{combined}")
        if is_audit and mng.exists():
            lines = [ln for ln in mng.read_text(encoding="utf-8").splitlines() if "Queue`1" in ln]
            require(not lines, f"refusal {label}: unexpected Queue CoreLib events before rejection: {lines[:3]}")
    print(f"PASS refusal {label}: {expected_methods * 5}/{expected_methods * 5} rejected fail-closed (0 Queue CoreLib events)")


def make_tampered_corelib(fx_core: Path, out: Path, label: str, needle: bytes, replacement: bytes) -> Path:
    data = bytearray(fx_core.read_bytes())
    idx = data.find(needle)
    require(idx >= 0, f"tamper {label}: needle not found in CoreLib")
    require(data.find(needle, idx + 1) < 0, f"tamper {label}: needle not unique in CoreLib")
    require(len(needle) == len(replacement), "tamper length mismatch")
    data[idx:idx + len(needle)] = replacement
    dst = out / f"CoreLib_tamper_{label}.dll"
    dst.write_bytes(bytes(data))
    return dst


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--hosts", required=True, type=Path)
    ap.add_argument("--runtime", required=True, type=Path)
    ap.add_argument("--dll", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--baseline", type=Path, default=None)
    ap.add_argument("--recovery-probe", type=Path, default=None)
    args = ap.parse_args()

    args.out.mkdir(parents=True, exist_ok=True)
    rt = args.runtime / "System.Runtime.dll"
    col = args.runtime / "System.Collections.dll"
    core = args.runtime / "System.Private.CoreLib.dll"
    require(sha256(rt) == RUNTIME_SHA, "System.Runtime.dll SHA mismatch")
    require(sha256(col) == COLLECTIONS_SHA, "System.Collections.dll SHA mismatch")
    require(sha256(core) == CORE_SHA, "System.Private.CoreLib.dll SHA mismatch")

    # 1. Capture .NET 10.0.14 oracle
    oracle_run = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", str(args.dll)],
                                capture_output=True, text=True, check=True, timeout=90)
    require(sha256(Path(oracle_run.stderr.strip())) == CORE_SHA, "oracle CoreLib mismatch")
    oracle_lines = [ln for ln in oracle_run.stdout.splitlines() if ln.strip()]
    require(len(oracle_lines) == len(ALL_METHODS), f"unexpected oracle count {len(oracle_lines)}")
    oracle_path = args.out / "QueueMigration.oracle.tsv"
    oracle_path.write_text("\n".join(oracle_lines) + "\n", encoding="ascii")
    print(f"ORACLE_OK .NET 10.0.14 ({len(oracle_lines)} methods)")

    # 2. Optional baseline check on frozenNY19
    if args.baseline is not None:
        p_base = run_host(args.baseline / "priority_plain.exe", args.dll, oracle_path, [], [rt, col, core])
        base_out = p_base.stdout + "\n" + p_base.stderr
        require(p_base.returncode != 0, "baseline unexpectedly passed!")
        require("Entry::IntExceptions" in base_out and "Entry::StringBasic" in base_out and
                "Entry::ObjectBasicAndWrap" in base_out, f"baseline did not reproduce expected failures:\n{base_out}")
        print("PASS baseline reproduction (frozenNY19 fails IntExceptions + rejects String*/Object* status=5)")

    # 3. Positive forward & reverse load order on BOTH priority_plain & bcl_audit_host
    check_positive(args.hosts, args.runtime, args.dll, oracle_path, args.out, "forward", [rt, col, core])
    check_positive(args.hosts, args.runtime, args.dll, oracle_path, args.out, "reverse", [core, col, rt])

    # 4. Bare-load standalone Queue<int> parity (zero framework deps!)
    bare_spec = args.out / "bare_int.tsv"
    filter_oracle(oracle_lines, {"IntBasic", "IntWrapAndGrow"}, bare_spec)
    p_bare = run_host(args.hosts / "priority_plain.exe", args.dll, bare_spec, [], [])
    require(p_bare.returncode == 0 and "PASS Entry::IntBasic 5" in p_bare.stdout and
            "PASS Entry::IntWrapAndGrow 5" in p_bare.stdout,
            f"bare-load Queue<int> regression:\n{p_bare.stdout}\n{p_bare.stderr}")
    print("PASS bare-load standalone Queue<int> parity (IntBasic + IntWrapAndGrow, 0 deps)")

    # 5. Refusal matrix (fail-closed before dispatch, 0 Queue CoreLib events)
    ref_all = args.out / "ref_all3.tsv"
    filter_oracle(oracle_lines, {"IntBasic", "StringBasic", "ObjectBasicAndWrap"}, ref_all)
    ref_str_obj = args.out / "ref_strobj.tsv"
    filter_oracle(oracle_lines, {"StringBasic", "ObjectBasicAndWrap"}, ref_str_obj)

    check_refusal(args.hosts, args.dll, ref_str_obj, args.out, "empty_deps", [], 2)
    check_refusal(args.hosts, args.dll, ref_all, args.out, "missing_core", [rt, col], 3)
    check_refusal(args.hosts, args.dll, ref_str_obj, args.out, "missing_collections", [rt, core], 2)
    check_refusal(args.hosts, args.dll, ref_all, args.out, "missing_runtime", [col, core], 3)
    check_refusal(args.hosts, args.dll, ref_all, args.out, "duplicate_core", [rt, col, core, core], 3)

    # 6. Targeted CoreLib tamper refusal tests
    # 6a. Tamper ThrowForEmptyQueue IL: 28 C2 23 00 06 73 C5 18 00 06 7A -> replace SR getter token with 060006ED (Object..ctor)
    t_empty = make_tampered_corelib(
        core, args.out, "throw_empty",
        bytes.fromhex("28 C2 23 00 06 73 C5 18 00 06 7A"),
        bytes.fromhex("28 ED 06 00 06 73 C5 18 00 06 7A"),
    )
    check_refusal(args.hosts, args.dll, ref_all, args.out, "tamper_throw_empty", [rt, col, t_empty], 3)

    # 6b. Tamper Queue<T>.Enqueue call to MoveNext (28 72 20 00 0A -> 28 71 20 00 0A, wrong signature Grow!)
    t_enq = make_tampered_corelib(
        core, args.out, "enqueue_movenext",
        bytes.fromhex("02 02 7C 6E 20 00 0A 28 72 20 00 0A 02 02 7B 6D 20 00 0A"),
        bytes.fromhex("02 02 7C 6E 20 00 0A 28 71 20 00 0A 02 02 7B 6D 20 00 0A"),
    )
    check_refusal(args.hosts, args.dll, ref_all, args.out, "tamper_enqueue_movenext", [rt, col, t_enq], 3)

    # 6c. Tamper Queue<T>.Clear Array.Clear call (28 87 02 00 06 -> 28 7F 02 00 06, wrong Array.Copy!)
    ref_clear = args.out / "ref_clear.tsv"
    filter_oracle(oracle_lines, {"IntBasic", "StringWrapClearGc", "ObjectSlotClearGc"}, ref_clear)
    t_clr = make_tampered_corelib(
        core, args.out, "clear_call",
        bytes.fromhex("02 7B 6F 20 00 0A 02 7B 6D 20 00 0A 28 87 02 00 06 2B 32"),
        bytes.fromhex("02 7B 6F 20 00 0A 02 7B 6D 20 00 0A 28 7F 02 00 06 2B 32"),
    )
    check_refusal(args.hosts, args.dll, ref_clear, args.out, "tamper_clear_call", [rt, col, t_clr], 3)

    # 7. Same-context C ABI recovery probe
    if args.recovery_probe is not None:
        p_rec = subprocess.run([str(args.recovery_probe), str(args.dll), str(rt), str(col), str(core), str(oracle_path)],
                               capture_output=True, text=True, timeout=120)
        require(p_rec.returncode == 0 and "RECOVERY_OK cases=9 passes=2" in p_rec.stdout,
                f"recovery probe failed (rc={p_rec.returncode}):\n{p_rec.stdout}\n{p_rec.stderr}")
        print(f"PASS recovery probe: {p_rec.stdout.strip()}")

    print("ALL_QUEUE_MIGRATION_CHECKS_PASSED")


if __name__ == "__main__":
    main()
