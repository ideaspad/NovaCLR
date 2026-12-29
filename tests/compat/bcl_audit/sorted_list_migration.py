"""Differential, audit, refusal, tamper, bare-load, and recovery verification for z821 (TASK-039/054)."""
import argparse
import struct
import subprocess
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]

sys.path.insert(0, str(ROOT / "tools" / "compat" / "bcl_audit"))
import linked_events  # noqa: E402

ALL_METHODS = [
    "IntIntBasicAndShift",
    "IntIntViews",
    "IntIntExceptions",
    "IntStringBasicAndViews",
    "IntStringGc",
    "StringIntBasicAndViews",
    "StringIntGc",
]

LINKED_ONLY_METHODS = [
    "IntIntViews",
    "IntStringBasicAndViews",
    "IntStringGc",
    "StringIntBasicAndViews",
    "StringIntGc",
]


def run_cmd(cmd, expect_rc=0):
    res = subprocess.run(cmd, capture_output=True, text=True)
    if expect_rc is not None and res.returncode != expect_rc:
        raise AssertionError(
            f"Command failed (rc={res.returncode}, expected {expect_rc}): {' '.join(str(c) for c in cmd)}\n"
            f"STDOUT:\n{res.stdout}\nSTDERR:\n{res.stderr}"
        )
    return res


def filter_tsv(oracle_path: Path, methods: list[str], out_path: Path) -> Path:
    keep = set(methods)
    lines = [l for l in oracle_path.read_text(encoding="utf-8").splitlines() if l.split("\t")[1] in keep]
    assert len(lines) == len(methods), f"missing methods in oracle: {methods}"
    out_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return out_path


def find_method_il_offset(pe_bytes: bytes, method_token: int) -> int:
    """Locate the first IL instruction byte offset in a PE image for a MethodDef token."""
    e_lfanew = struct.unpack_from("<I", pe_bytes, 0x3C)[0]
    assert pe_bytes[e_lfanew:e_lfanew + 4] == b"PE\0\0"
    num_sec = struct.unpack_from("<H", pe_bytes, e_lfanew + 6)[0]
    opt_size = struct.unpack_from("<H", pe_bytes, e_lfanew + 20)[0]
    opt_off = e_lfanew + 24
    magic = struct.unpack_from("<H", pe_bytes, opt_off)[0]
    dd_off = opt_off + (112 if magic == 0x20B else 96)
    cli_rva = struct.unpack_from("<I", pe_bytes, dd_off + 14 * 8)[0]
    sec_off = opt_off + opt_size
    sections = []
    for i in range(num_sec):
        s = sec_off + i * 40
        vsize, vrva, rsize, rptr = struct.unpack_from("<IIII", pe_bytes, s + 8)
        sections.append((vrva, max(vsize, rsize), rptr))

    def rva_to_off(rva: int) -> int:
        for vrva, vlen, rptr in sections:
            if vrva <= rva < vrva + vlen:
                return rptr + (rva - vrva)
        raise ValueError(f"RVA 0x{rva:x} not mapped")

    cli_off = rva_to_off(cli_rva)
    meta_rva = struct.unpack_from("<I", pe_bytes, cli_off + 8)[0]
    meta_off = rva_to_off(meta_rva)
    ver_len = struct.unpack_from("<I", pe_bytes, meta_off + 12)[0]
    pos = meta_off + 16 + ver_len
    pos = (pos + 3) & ~3
    num_streams = struct.unpack_from("<H", pe_bytes, pos + 2)[0]
    pos += 4
    tilde_off = 0
    for _ in range(num_streams):
        soff, ssize = struct.unpack_from("<II", pe_bytes, pos)
        pos += 8
        end = pe_bytes.index(b"\0", pos)
        name = pe_bytes[pos:end].decode("ascii")
        pos = ((end + 1) + 3) & ~3
        if name == "#~":
            tilde_off = meta_off + soff
            break
    assert tilde_off
    heap_sizes = pe_bytes[tilde_off + 6]
    valid = struct.unpack_from("<Q", pe_bytes, tilde_off + 8)[0]
    str_sz = 4 if (heap_sizes & 1) else 2
    guid_sz = 4 if (heap_sizes & 2) else 2
    blob_sz = 4 if (heap_sizes & 4) else 2
    counts = {}
    p = tilde_off + 24
    for tid in range(64):
        if (valid >> tid) & 1:
            counts[tid] = struct.unpack_from("<I", pe_bytes, p)[0]
            p += 4

    def idx(tids):
        m = max(counts.get(t, 0) for t in tids)
        bits = (len(tids) - 1).bit_length()
        return 4 if m >= (1 << (16 - bits)) else 2

    def simple(tid):
        return 4 if counts.get(tid, 0) >= 65536 else 2

    # Compute row sizes for tables 0..5 before table 6 (MethodDef).
    row_sizes = {
        0: 2 + str_sz + 3 * guid_sz,
        1: idx([0, 0x1A, 0x23, 1]) + 2 * str_sz,
        2: 4 + 2 * str_sz + idx([2, 1, 0x1B]) + simple(4) + simple(6),
        3: simple(4),
        4: 2 + str_sz + blob_sz,
        5: simple(6),
        6: 4 + 2 + 2 + str_sz + blob_sz + simple(8),
    }
    for tid in range(6):
        p += counts.get(tid, 0) * row_sizes[tid]
    rid = (method_token & 0x00FFFFFF) - 1
    method_rva = struct.unpack_from("<I", pe_bytes, p + rid * row_sizes[6])[0]
    assert method_rva != 0
    body_off = rva_to_off(method_rva)
    hdr = pe_bytes[body_off]
    if (hdr & 3) == 2:
        return body_off + 1
    assert (hdr & 3) == 3
    hdr_bytes = ((struct.unpack_from("<H", pe_bytes, body_off)[0] >> 12) & 0xF) * 4
    return body_off + hdr_bytes


def tamper_method(src_dll: Path, dst_dll: Path, method_token: int, byte_offset: int = 0, opcode: int = 0xFD) -> Path:
    data = bytearray(src_dll.read_bytes())
    il_off = find_method_il_offset(data, method_token) + byte_offset
    data[il_off] = opcode if data[il_off] != opcode else 0xFE
    dst_dll.parent.mkdir(parents=True, exist_ok=True)
    dst_dll.write_bytes(data)
    return dst_dll


def validate_audit_streams(trace_path: Path, managed_path: Path, label: str):
    trace_rows = [l.split("\t") for l in trace_path.read_text(encoding="utf-8").splitlines() if l]
    native_100b8 = [r for r in trace_rows if len(r) >= 6 and r[5].upper() == "100B8"]
    assert not native_100b8, f"{label}: unexpected native 100B8 SortedList trace hits: {native_100b8[:5]}"

    managed_rows = [l.split("\t") for l in managed_path.read_text(encoding="utf-8").splitlines() if l]
    assert managed_rows, f"{label}: empty managed.tsv"
    roots = list(linked_events.parse_events(managed_rows))
    assert len(roots) >= 1000, f"{label}: unexpectedly few managed roots ({len(roots)})"

    callees = Counter(r[7] for r in managed_rows if len(r) >= 9 and r[8] in ("enter", "service"))
    events = Counter(r[8] for r in managed_rows if len(r) >= 9)
    required_substrings = [
        "SortedList`2::.ctor",
        "SortedList`2::Add",
        "SortedList`2::Insert",
        "SortedList`2::EnsureCapacity",
        "SortedList`2::set_Capacity",
        "SortedList`2::Remove",
        "SortedList`2::RemoveAt",
        "SortedList`2::Clear",
        "SortedList`2::TrimExcess",
        "SortedList`2::TryGetValue",
        "SortedList`2::ContainsKey",
        "SortedList`2::ContainsValue",
        "SortedList`2::IndexOfKey",
        "SortedList`2::IndexOfValue",
        "SortedList`2::get_Item",
        "SortedList`2::set_Item",
        "SortedList`2::GetKeyAtIndex",
        "SortedList`2::GetValueAtIndex",
        "SortedList`2::SetValueAtIndex",
        "SortedList`2::get_Keys",
        "SortedList`2::get_Values",
        "KeyList::get_Item",
        "KeyList::Contains",
        "KeyList::IndexOf",
        "KeyList::CopyTo",
        "KeyList::Add",
        "ValueList::get_Item",
        "ValueList::Contains",
        "ValueList::IndexOf",
        "ValueList::CopyTo",
        "ValueList::Add",
        "Array::BinarySearch",
        "GenericArraySortHelper`1::BinarySearch",
        "Int32::CompareTo",
        "String::CompareTo",
        "Array::IndexOf",
        "EqualityComparer`1::IndexOf",
        "StringEqualityComparer::Equals",
        "Array::Copy",
        "Buffer::Memmove",
        "Buffer::BulkMoveWithWriteBarrier",
        "Array::Clear",
        "SpanHelpers::ClearWithReferences",
        "ArgumentOutOfRangeException::ThrowIfNegative",
        "ArgumentNullException::ThrowIfNull",
        "System.SR::GetResourceString",
    ]
    missing = [s for s in required_substrings if not any(s in k for k in callees)]
    assert not missing, f"{label}: missing expected IL callees in managed.tsv: {missing}"
    assert events["throw"] > 0 and events["unwind"] > 0, f"{label}: expected throw/unwind events: {events}"
    print(f"  [AUDIT OK] {label}: rows={len(managed_rows)} roots={len(roots)} "
          f"enter={events['enter']} service={events['service']} throw={events['throw']} "
          f"unwind={events['unwind']} native_100B8=0")


def assert_refused(plain_exe: Path, audit_exe: Path, dll: Path, tsv: Path,
                   deps: list[Path], label: str, work_dir: Path,
                   allowed_statuses=("status=5",)):
    args = []
    for d in deps:
        args += ["--load", str(d)]
    # 1. Plain host must fail closed on every row
    res_p = run_cmd([str(plain_exe)] + args + [str(dll), str(tsv)], expect_rc=1)
    assert any(s in res_p.stderr for s in allowed_statuses) and "PASS " not in res_p.stdout, (
        f"{label} (plain): expected {allowed_statuses} refusal.\nSTDOUT:\n{res_p.stdout}\nSTDERR:\n{res_p.stderr}"
    )
    # 2. Audit host must fail closed and emit 0 SortedList managed events
    tr = work_dir / f"{label}_trace.tsv"
    mg = work_dir / f"{label}_managed.tsv"
    for p in (tr, mg):
        if p.exists():
            p.unlink()
    res_a = run_cmd([str(audit_exe)] + args + [str(dll), str(tsv), str(tr), str(mg)], expect_rc=1)
    assert any(s in res_a.stderr for s in allowed_statuses) and "PASS " not in res_a.stdout, (
        f"{label} (audit): expected {allowed_statuses} refusal.\nSTDOUT:\n{res_a.stdout}\nSTDERR:\n{res_a.stderr}"
    )
    mg_lines = [l for l in mg.read_text(encoding="utf-8").splitlines() if l] if mg.exists() else []
    sl_lines = [l for l in mg_lines if "SortedList" in l or "KeyList" in l or "ValueList" in l]
    assert not sl_lines, f"{label}: refused run emitted SortedList managed events: {sl_lines[:5]}"
    hit = next(s for s in allowed_statuses if s in res_p.stderr)
    print(f"  [REFUSED OK] {label}: {hit} on plain+audit, 0 SortedList managed events")


def build_fixture(work: Path, runtime: Path):
    """Generate a fresh .NET 10.0.14 reference result for this run."""
    dotnet = runtime.parents[2] / "dotnet.exe"
    sdk = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    dll = work / "SortedListMigration.dll"
    run_cmd([str(dotnet), str(sdk), "-nologo", "-nostdlib+", "-noconfig", "-optimize+",
             "-langversion:14", "-out:" + str(dll),
             *["-r:" + str(ref) for ref in sorted(refs.glob("*.dll"))],
             str(Path(__file__).with_name("SortedListMigration.cs"))])
    dll.with_suffix(".runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable",'
        '"framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}',
        encoding="ascii",
    )
    reference = run_cmd([str(dotnet), str(dll)]).stdout
    oracle = work / "oracle.tsv"
    oracle.write_text(reference, encoding="utf-8")
    return dll, oracle


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--hosts", type=Path, required=True)
    ap.add_argument("--runtime", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--recovery", type=Path, required=True)
    ap.add_argument("--baseline", type=Path, help="Optional pre-migration host directory")
    args = ap.parse_args()
    runtime = args.runtime.resolve()
    runtime_dll = runtime / "System.Runtime.dll"
    collections_dll = runtime / "System.Collections.dll"
    corelib_dll = runtime / "System.Private.CoreLib.dll"
    plain = args.hosts / "priority_plain.exe"
    compat = args.hosts / "compat_priority.exe"
    audit = args.hosts / "bcl_audit_host.exe"
    probe = args.recovery
    work = args.out.resolve()
    work.mkdir(parents=True)
    dll, oracle = build_fixture(work, runtime)

    linked_only_tsv = filter_tsv(oracle, LINKED_ONLY_METHODS, work / "linked_only.tsv")
    keylist_item_tsv = filter_tsv(oracle, ["IntIntViews", "IntStringBasicAndViews"], work / "keylist_item.tsv")
    bare_int_tsv = filter_tsv(oracle, ["IntIntBasicAndShift"], work / "bare_int.tsv")

    print("1. Positive forward & reverse dependency orders (plain, compat, audit)...")
    for order_name, deps in [
        ("forward", [runtime_dll, collections_dll, corelib_dll]),
        ("reverse", [corelib_dll, collections_dll, runtime_dll]),
    ]:
        load_args = []
        for d in deps:
            load_args += ["--load", str(d)]
        res_p = run_cmd([str(plain)] + load_args + [str(dll), str(oracle)], expect_rc=0)
        assert "methods=7 rows=35 exceptions=0" in res_p.stdout, res_p.stdout
        res_c = run_cmd([str(compat)] + load_args + [str(dll), str(oracle), str(work / f"compat_{order_name}.tsv")], expect_rc=0)
        assert "methods=7 rows=35 exceptions=0" in res_c.stdout, res_c.stdout
        tr = work / f"trace_{order_name}.tsv"
        mg = work / f"managed_{order_name}.tsv"
        res_a = run_cmd([str(audit)] + load_args + [str(dll), str(oracle), str(tr), str(mg)], expect_rc=0)
        assert "methods=7 rows=35 exceptions=0" in res_a.stdout, res_a.stdout
        validate_audit_streams(tr, mg, f"SortedListMigration_{order_name}")

    if args.baseline:
        print("2. NY20 baseline comparison (reproducing pre-fix failures)...")
        base_plain = args.baseline / "priority_plain.exe"
        res_base = run_cmd([str(base_plain), "--load", str(runtime_dll), "--load", str(collections_dll),
                            "--load", str(corelib_dll), str(dll), str(oracle)], expect_rc=1)
        passed_base = [l for l in res_base.stdout.splitlines() if l.startswith("PASS ")]
        assert len(passed_base) == 1 and "IntIntBasicAndShift" in passed_base[0], (
            f"Unexpected baseline passes: {passed_base}"
        )
        print(f"  [BASELINE OK] frozenNY20 fails 6/7 methods (only bare IntIntBasicAndShift passed)")

    print("3. Bare-load standalone parity (0 deps -> IntIntBasicAndShift passes via sorted_list.inc)...")
    res_bare = run_cmd([str(plain), str(dll), str(bare_int_tsv)], expect_rc=0)
    assert "methods=1 rows=5 exceptions=0" in res_bare.stdout, res_bare.stdout
    tr_bare = work / "bare_trace.tsv"
    mg_bare = work / "bare_managed.tsv"
    res_bare_a = run_cmd([str(audit), str(dll), str(bare_int_tsv), str(tr_bare), str(mg_bare)], expect_rc=0)
    assert "methods=1 rows=5 exceptions=0" in res_bare_a.stdout, res_bare_a.stdout
    bare_trace = tr_bare.read_text(encoding="utf-8")
    assert "100B8" in bare_trace, "Expected native 100B8 SortedList hits in bare-load mode"
    print("  [BARE-LOAD OK] IntIntBasicAndShift 5/5 passes with 0 deps via standalone sorted_list.inc")

    print("4. Refusal matrix (missing / duplicate dependencies)...")
    assert_refused(plain, audit, dll, linked_only_tsv, [], "empty_deps", work)
    assert_refused(plain, audit, dll, oracle, [runtime_dll, collections_dll], "missing_core", work)
    assert_refused(plain, audit, dll, linked_only_tsv, [runtime_dll, corelib_dll], "missing_collections", work)
    assert_refused(plain, audit, dll, oracle, [collections_dll, corelib_dll], "missing_runtime", work)
    assert_refused(plain, audit, dll, oracle, [runtime_dll, collections_dll, collections_dll, corelib_dll], "duplicate_collections", work)
    assert_refused(plain, audit, dll, oracle, [runtime_dll, collections_dll, corelib_dll, corelib_dll], "duplicate_core", work)

    print("5. Tamper matrix (mutated System.Collections.dll & CoreLib IL)...")
    tamper_dir = work / "tampered"
    # System.Collections.dll tokens from .NET 10.0.14:
    # 0x060001CE = SortedList`2.Add, 0x060001FA = SortedList`2.Insert, 0x06000221 = KeyList.get_Item
    col_add = tamper_method(collections_dll, tamper_dir / "col_add.dll", 0x060001CE, opcode=0x2A)
    col_ins = tamper_method(collections_dll, tamper_dir / "col_insert.dll", 0x060001FA, opcode=0xFD)
    col_kl = tamper_method(collections_dll, tamper_dir / "col_kl_item.dll", 0x06000221, opcode=0xFD)
    assert_refused(plain, audit, dll, oracle, [runtime_dll, col_add, corelib_dll], "tamper_col_add_ret", work, ("status=5",))
    assert_refused(plain, audit, dll, oracle, [runtime_dll, col_ins, corelib_dll], "tamper_col_insert_op", work, ("status=3", "status=5"))
    assert_refused(plain, audit, dll, keylist_item_tsv, [runtime_dll, col_kl, corelib_dll], "tamper_col_keylist_item", work, ("status=3", "status=5"))

    # System.Private.CoreLib.dll tokens from .NET 10.0.14:
    # 0x060002B8 = Array.BinarySearch<T>(5), 0x0600A28C = GenericArraySortHelper`1.BinarySearch(4)
    core_bs = tamper_method(corelib_dll, tamper_dir / "core_binsearch.dll", 0x060002B8, opcode=0xFD)
    core_gbs = tamper_method(corelib_dll, tamper_dir / "core_gen_binsearch.dll", 0x0600A28C, opcode=0xFD)
    assert_refused(plain, audit, dll, oracle, [runtime_dll, collections_dll, core_bs], "tamper_core_binsearch", work, ("status=3", "status=5"))
    assert_refused(plain, audit, dll, oracle, [runtime_dll, collections_dll, core_gbs], "tamper_core_gen_binsearch", work, ("status=3", "status=5"))

    print("6. Same-context C ABI recovery probe (novaclr.h only)...")
    res_probe = run_cmd([str(probe), str(dll), str(runtime_dll), str(collections_dll), str(corelib_dll), str(oracle)], expect_rc=0)
    print(f"  [RECOVERY OK] {res_probe.stdout.strip()}")

    print("ALL SORTEDLIST MIGRATION CHECKS PASSED!")


if __name__ == "__main__":
    main()
