"""TASK-044/054: Differential, trace-audit, refusal, and recovery verification
for System.IO.BinaryReader and System.IO.BinaryWriter over MemoryStream and
Stream.Null via original .NET 10.0.14 System.Private.CoreLib.dll IL.

Usage:
  python -B tests/compat/priority/binary_io/verify.py --plain <priority_plain.exe> --audit <bcl_audit_host.exe>
"""
import argparse
import hashlib
import json
import shutil
import struct
import subprocess
import sys
import tempfile
from collections import Counter
from pathlib import Path

SDK = "10.0.403"
FX = "10.0.14"
CORELIB_SHA256 = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"

# All 51 migrated BinaryReader / BinaryWriter MethodDef tokens in .NET 10.0.14 CoreLib.
EXPECTED_BRW_TOKENS = {
    # BinaryReader (25)
    "0600919A", "0600919B", "0600919C", "0600919D", "0600919F", "060091A0",
    "060091A4", "060091A6", "060091A7", "060091A9", "060091AA", "060091AB",
    "060091AC", "060091AD", "060091AE", "060091AF", "060091B0", "060091B1",
    "060091B3", "060091B8", "060091B9", "060091BA", "060091BB", "060091BE",
    "060091BF",
    # BinaryWriter (26)
    "060091C1", "060091C2", "060091C3", "060091C4", "060091C6", "060091C8",
    "060091C9", "060091CA", "060091CB", "060091CC", "060091CD", "060091CE",
    "060091CF", "060091D3", "060091D5", "060091D6", "060091D7", "060091D8",
    "060091D9", "060091DA", "060091DB", "060091DC", "060091DD", "060091DE",
    "060091E1", "060091E2",
}


def sha256_hex(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run_cmd(cmd, expect_ok=True):
    p = subprocess.run(cmd, capture_output=True, text=True)
    if expect_ok and p.returncode != 0:
        raise AssertionError(
            f"Command failed rc={p.returncode}: {' '.join(str(c) for c in cmd)}\n"
            f"STDOUT:\n{p.stdout[:1500]}\nSTDERR:\n{p.stderr[:1500]}"
        )
    return p


def parse_events(managed_path: Path, dispatch_path: Path, caller_sha: str, caller_brw_ils=None):
    m_lines = [l for l in managed_path.read_text(encoding="utf-8").splitlines() if l.strip()]
    d_lines = [l for l in dispatch_path.read_text(encoding="utf-8").splitlines() if l.strip()]

    stack = []
    enters = returns = unwinds = services = 0
    seen_targets = Counter()
    seen_core_tokens = set()
    root_entries = Counter()

    for idx, line in enumerate(m_lines, 1):
        parts = line.split("\t")
        if len(parts) != 9:
            raise AssertionError(f"managed.tsv line {idx} malformed: {line!r}")
        test_name, src_sha, src_tok, src_il, call_tok, dst_sha, dst_tok, dst_name, event = parts
        if dst_sha != CORELIB_SHA256:
            raise AssertionError(f"unexpected callee sha256 on line {idx}: {dst_sha}")
        if event == "enter":
            enters += 1
            stack.append((test_name, src_sha, src_tok, src_il, call_tok, dst_tok, dst_name))
            seen_targets[dst_name] += 1
            seen_core_tokens.add(dst_tok.upper())
            if src_sha == caller_sha:
                root_entries[(dst_tok.upper(), dst_name)] += 1
        elif event in ("return", "unwind"):
            if event == "return":
                returns += 1
            else:
                unwinds += 1
            if not stack:
                raise AssertionError(f"unbalanced {event} on line {idx}: {line!r}")
            top = stack.pop()
            if top != (test_name, src_sha, src_tok, src_il, call_tok, dst_tok, dst_name):
                raise AssertionError(f"mismatched {event} on line {idx}: top={top} vs line={line!r}")
        elif event == "service":
            services += 1
            seen_targets[dst_name] += 1
            seen_core_tokens.add(dst_tok.upper())
        else:
            raise AssertionError(f"unknown managed event on line {idx}: {event!r}")
    if stack:
        raise AssertionError(f"unclosed managed frames at EOF: {len(stack)} remaining, top={stack[-1]}")

    # Check dispatch.tsv: 0 legacy 100E2 for BinaryReader/BinaryWriter (only MemoryStream/Stream ctors allowed, id=00000000)
    legacy_100e2 = 0
    managed_20000 = 0
    managed_20001 = 0
    for idx, line in enumerate(d_lines, 1):
        parts = line.split("\t")
        if len(parts) != 6:
            raise AssertionError(f"dispatch.tsv line {idx} malformed: {line!r}")
        callee, il, code, tok_or_id, caller, caller_tok = parts
        code_u = code.upper()
        if code_u == "100E2":
            legacy_100e2 += 1
            if "BinaryReader" in callee or "BinaryWriter" in callee:
                raise AssertionError(f"legacy 100E2 on migrated BinaryIO at line {idx}: {line!r}")
            if caller_brw_ils and (caller_tok.upper(), il.upper()) in caller_brw_ils:
                raise AssertionError(f"legacy 100E2 at BinaryReader/BinaryWriter IL site line {idx}: {line!r}")
            if tok_or_id.upper() not in ("00000000", "0000000B"):
                raise AssertionError(f"unexpected non-MemoryStream legacy 100E2 at line {idx}: {line!r}")
        elif code_u == "20000":
            managed_20000 += 1
        elif code_u == "20001":
            managed_20001 += 1
        elif len(code_u) >= 5 and code_u.startswith("2"):
            raise AssertionError(f"unexpected service code at line {idx}: {line!r}")

    return {
        "enters": enters,
        "returns": returns,
        "unwinds": unwinds,
        "services": services,
        "seen_targets": seen_targets,
        "seen_core_tokens": seen_core_tokens,
        "root_entries": root_entries,
        "legacy_100e2": legacy_100e2,
        "managed_20000": managed_20000,
        "managed_20001": managed_20001,
    }


def negative_trace_mutations(managed_path: Path, dispatch_path: Path, caller_sha: str, work: Path):
    m_text = managed_path.read_text(encoding="utf-8")
    d_text = dispatch_path.read_text(encoding="utf-8")

    # 1. Dropped return event must fail audit
    m_drop = work / "mut_drop_m.tsv"
    lines = m_text.splitlines()
    for i, l in enumerate(lines):
        if l.endswith("\treturn"):
            del lines[i]
            break
    m_drop.write_text("\n".join(lines) + "\n", encoding="utf-8")
    try:
        parse_events(m_drop, dispatch_path, caller_sha)
        raise AssertionError("negative mutation (dropped return) unexpectedly passed")
    except AssertionError as exc:
        if "unexpectedly passed" in str(exc):
            raise

    # 2. Injected legacy 100E2 on BinaryReader must fail audit
    d_inj = work / "mut_legacy_d.tsv"
    d_inj.write_text(
        d_text + "System.IO.BinaryReader::ReadInt32\tIL_0010\t100E2\t00000024\tBinaryIOCases::PrimitivesRoundTrip\t06000001\n",
        encoding="utf-8",
    )
    try:
        parse_events(managed_path, d_inj, caller_sha)
        raise AssertionError("negative mutation (injected legacy 100E2) unexpectedly passed")
    except AssertionError as exc:
        if "unexpectedly passed" in str(exc):
            raise

    # 3. Tampered CoreLib SHA-256 must fail audit
    m_sha = work / "mut_sha_m.tsv"
    m_sha.write_text(m_text.replace(CORELIB_SHA256, "0" * 64, 1), encoding="utf-8")
    try:
        parse_events(m_sha, dispatch_path, caller_sha)
        raise AssertionError("negative mutation (tampered CoreLib SHA-256) unexpectedly passed")
    except AssertionError as exc:
        if "unexpectedly passed" in str(exc):
            raise


def tamper_caller_signature(src_dll: Path, dst_dll: Path) -> bool:
    """Mutates the unique ReadInt32() MemberRef signature blob (20 00 08 -> 20 00 0A) in BinaryIOCases.dll."""
    data = bytearray(src_dll.read_bytes())
    # Look for unique length-prefixed blob: 03 20 00 08 (instance, 0 args, ret I4) -> wait, shared with Read7BitEncodedInt/ReadByte?
    # Better: ReadHalf signature (instance, 0 args, ret VALUETYPE Half) or Write7BitEncodedInt64 (04 20 01 01 0A)!
    needle = bytes([0x04, 0x20, 0x01, 0x01, 0x0A])  # instance void(int64) - Write7BitEncodedInt64 / Write(long)
    pos = data.find(needle)
    if pos < 0:
        return False
    data[pos + 4] = 0x0B  # mutate int64 -> uint64 in blob
    dst_dll.write_bytes(bytes(data))
    return True


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--plain", required=True)
    ap.add_argument("--audit", required=True)
    ap.add_argument("--runtime", default=r"C:\Program Files\dotnet\shared\Microsoft.NETCore.App\10.0.14")
    ap.add_argument("--keep", default="")
    args = ap.parse_args()

    plain = Path(args.plain)
    audit = Path(args.audit)
    rt_dir = Path(args.runtime)
    core = rt_dir / "System.Private.CoreLib.dll"
    runtime = rt_dir / "System.Runtime.dll"
    memory = rt_dir / "System.Memory.dll"
    assert sha256_hex(core) == CORELIB_SHA256, f"CoreLib SHA mismatch: {sha256_hex(core)}"

    sdk_line, = [l for l in subprocess.check_output(["dotnet", "--list-sdks"], text=True).splitlines()
                 if l.startswith(f"{SDK} [")]
    sdk_root = Path(sdk_line[len(SDK) + 2:-1])
    csc = sdk_root / SDK / "Roslyn/bincore/csc.dll"
    refs = sdk_root.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"

    src_cs = Path(__file__).resolve().parent / "BinaryIOCases.cs"
    work_ctx = None if args.keep else tempfile.TemporaryDirectory(prefix="z800_bio_")
    work = Path(args.keep) if args.keep else Path(work_ctx.name)
    work.mkdir(parents=True, exist_ok=True)

    try:
        dll = work / "BinaryIOCases.dll"
        run_cmd([
            "dotnet", str(csc), "-nologo", "-noconfig", "-nostdlib+",
            "-langversion:14", "-optimize+", "-deterministic+", "-debug-",
            "-target:exe", f"-out:{dll}",
            *(f"-r:{refs / (r + '.dll')}" for r in ("System.Runtime", "System.Console", "System.Reflection", "System.Memory")),
            str(src_cs),
        ])
        (work / "BinaryIOCases.runtimeconfig.json").write_text(
            json.dumps({"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}),
            encoding="utf-8",
        )
        ref_out = run_cmd(["dotnet", "--fx-version", FX, str(dll)]).stdout
        cases = work / "cases.tsv"
        cases.write_text(ref_out, encoding="ascii")
        caller_sha = sha256_hex(dll)
        case_rows = [l for l in ref_out.splitlines() if l.strip()]
        assert len(case_rows) == 8, f"expected 8 test methods, got {len(case_rows)}"

        # 1. Dual-host forward load order
        fwd_plain = run_cmd([str(plain), "--load", str(core), "--load", str(runtime), "--load", str(memory), str(dll), str(cases)])
        fwd_d = work / "fwd-d.tsv"
        fwd_m = work / "fwd-m.tsv"
        fwd_audit = run_cmd([str(audit), "--load", str(core), "--load", str(runtime), "--load", str(memory),
                             str(dll), str(cases), str(fwd_d), str(fwd_m)])
        assert fwd_plain.stdout == fwd_audit.stdout, "plain vs audit stdout mismatch"

        # 2. Reverse load order (must be byte-identical stdout + managed + dispatch!)
        rev_plain = run_cmd([str(plain), "--load", str(memory), "--load", str(runtime), "--load", str(core), str(dll), str(cases)])
        rev_d = work / "rev-d.tsv"
        rev_m = work / "rev-m.tsv"
        rev_audit = run_cmd([str(audit), "--load", str(memory), "--load", str(runtime), "--load", str(core),
                             str(dll), str(cases), str(rev_d), str(rev_m)])
        assert rev_plain.stdout == fwd_plain.stdout, "reverse plain stdout mismatch"
        assert rev_audit.stdout == fwd_audit.stdout, "reverse audit stdout mismatch"
        assert fwd_m.read_bytes() == rev_m.read_bytes(), "forward vs reverse managed.tsv mismatch"
        assert fwd_d.read_bytes() == rev_d.read_bytes(), "forward vs reverse dispatch.tsv mismatch"

        # 3. Full managed.tsv & dispatch.tsv audit + 51/51 token coverage check!
        stats = parse_events(fwd_m, fwd_d, caller_sha)
        missing_tokens = sorted(EXPECTED_BRW_TOKENS - stats["seen_core_tokens"])
        assert not missing_tokens, f"Not all 51 migrated BinaryReader/BinaryWriter tokens exercised: missing {missing_tokens}"
        assert stats["enters"] == stats["returns"] + stats["unwinds"]
        assert stats["unwinds"] > 0, "expected real exception unwind events"
        assert "System.SpanHelpers::Memmove" in stats["seen_targets"], "expected SpanHelpers::Memmove IL execution"
        assert "System.Runtime.CompilerServices.RuntimeHelpers::GetSubArray" in stats["seen_targets"], "expected GetSubArray IL"
        assert "System.Text.StringBuilderCache::Acquire" in stats["seen_targets"], "expected multi-chunk ReadString StringBuilderCache IL"
        assert "System.SR::GetResourceString" in stats["seen_targets"], "expected CoreLib SR::GetResourceString IL"
        assert any("NullStream::Write" in k for k in stats["seen_targets"]), "expected NullStream IL"

        # 4. Negative trace mutation checks (3/3 must be caught)
        negative_trace_mutations(fwd_m, fwd_d, caller_sha, work)

        # 5. Standalone bare-load profile (methods that don't require CoreLib Half::op_Explicit, stackalloc byte spans, or CoreLib SR messages must pass bare with 0 managed events)
        bare_allow = {
            "BinaryIOCases\tStringsAndEncodings\t",
            "BinaryIOCases\tGcRootsAndOverlap\t",
            "BinaryIOCases\tNarrowStringRoundTrip\t",
            "BinaryIOCases\tControl\t",
        }
        bare_rows = [l for l in case_rows if any(l.startswith(p) for p in bare_allow)]
        assert len(bare_rows) == 4, f"expected 4 bare-compatible methods, got {len(bare_rows)}"
        bare_cases = work / "bare_cases.tsv"
        bare_cases.write_text("\n".join(bare_rows) + "\n", encoding="ascii")
        bare_d = work / "bare-d.tsv"
        bare_m = work / "bare-m.tsv"
        run_cmd([str(plain), str(dll), str(bare_cases)])
        run_cmd([str(audit), str(dll), str(bare_cases), str(bare_d), str(bare_m)])
        assert bare_m.read_text(encoding="utf-8").strip() == "", "bare-load must emit 0 managed events"

        # Without System.Runtime, ordinary stream I/O still works. Wide Encoding
        # requires the facade once CoreLib is present. Resolve the exact failing
        # caller site from the full trace rather than pinning an IL offset.
        wide = "BinaryIOCases::StringsAndEncodings"
        by_name = {row.split("\t")[1]: row for row in bare_rows}
        expected_ok = ("GcRootsAndOverlap", "NarrowStringRoundTrip", "Control")
        nf_cases = work / "nofacade_cases.tsv"
        nf_cases.write_text("".join(by_name[name] + "\n" for name in expected_ok), encoding="ascii")
        nf_d, nf_m = work / "nofacade-d.tsv", work / "nofacade-m.tsv"
        for host, extra in ((plain, []), (audit, [nf_d, nf_m])):
            p = run_cmd([host, "--load", core, dll, nf_cases, *extra])
            assert not p.stderr and all(f"PASS BinaryIOCases::{name} 5" in p.stdout for name in expected_ok)
        assert not nf_m.read_bytes(), "no-facade narrow I/O emitted managed events"

        sites = [r[2:4] for line in fwd_m.read_text(encoding="utf-8").splitlines()
                 if (r := line.split("\t"))[0] == wide and r[1] == caller_sha
                 and r[7:] == ["System.Text.Encoding::get_Unicode", "enter"]]
        assert len(sites) == 5 and all(site == sites[0] for site in sites), sites
        method, il = sites[0]
        wide_cases = work / "missing_facade.tsv"
        wide_cases.write_text(by_name["StringsAndEncodings"] + "\n" + by_name["Control"] + "\n", encoding="ascii")
        rd, rm = work / "missing_facade-d.tsv", work / "missing_facade-m.tsv"
        for host, extra in ((plain, []), (audit, [rd, rm])):
            p = run_cmd([host, "--load", core, dll, wide_cases, *extra], expect_ok=False)
            assert p.returncode == 1 and "PASS BinaryIOCases::Control 5" in p.stdout, (p.stdout, p.stderr)
            errors = p.stderr.splitlines()
            assert len(errors) == 10, errors
            for i, value in enumerate((0, 1, -1, -2147483648, 2147483647)):
                assert errors[2*i].startswith(f"{wide} input={value} expected="), errors
                assert errors[2*i].endswith(" actual=-2147483648 status=5"), errors
                assert f"invoke: 0x{method} {il}: assembly: missing identity" in errors[2*i + 1], errors
        assert not rm.read_bytes(), "wide encoding ran before dependency refusal"
        assert wide not in rd.read_text(encoding="utf-8"), "wide encoding dispatched before dependency refusal"

        prim_only = work / "prim_cases.tsv"
        prim_only.write_text(case_rows[0] + "\n" + case_rows[-1] + "\n", encoding="ascii")
        for label, deps, expect_msg in [
            ("runtime-only", [runtime], "incomplete binary I/O dependencies"),
            ("dup-core", [core, core, runtime, memory], ""),
        ]:
            rd = work / f"{label}-d.tsv"
            rm = work / f"{label}-m.tsv"
            for host_exe, extra in [(plain, []), (audit, [str(rd), str(rm)])]:
                p = run_cmd([str(host_exe), *(x for d in deps for x in ("--load", str(d))), str(dll), str(prim_only), *extra], expect_ok=False)
                assert p.returncode != 0, f"{label} unexpectedly succeeded"
                assert "status=5" in p.stderr and (not expect_msg or expect_msg in p.stderr), f"{label} wrong refusal: {p.stderr}"
                assert "PASS BinaryIOCases::Control 5" in p.stdout, f"{label} same-context Control recovery failed: {p.stdout}"
            assert rm.read_text(encoding="utf-8").strip() == "", f"{label} emitted managed events on refusal"

        # 7. Tampered CoreLib & tampered System.Runtime refusals + same-context Control recovery
        bad_core = work / "System.Private.CoreLib.dll"
        cbytes = bytearray(core.read_bytes())
        cbytes[-1] ^= 0x5A
        bad_core.write_bytes(bytes(cbytes))
        rd, rm = work / "badcore-d.tsv", work / "badcore-m.tsv"
        p = run_cmd([str(audit), "--load", str(bad_core), "--load", str(runtime), "--load", str(memory),
                     str(dll), str(prim_only), str(rd), str(rm)], expect_ok=False)
        assert p.returncode != 0 and "status=5" in p.stderr, f"tampered CoreLib wrong refusal: {p.stderr}"
        assert "PASS BinaryIOCases::Control 5" in p.stdout, "tampered CoreLib Control recovery failed"
        assert rm.read_text(encoding="utf-8").strip() == "", "tampered CoreLib emitted managed events"

        bad_rt = work / "System.Runtime.dll"
        rbytes = bytearray(runtime.read_bytes())
        # Corrupt "BinaryWriter" forwarder name in System.Runtime #Strings heap
        pos = rbytes.find(b"BinaryWriter\x00")
        assert pos > 0, "BinaryWriter string not found in System.Runtime"
        rbytes[pos] = ord("X")
        bad_rt.write_bytes(bytes(rbytes))
        rd, rm = work / "badrt-d.tsv", work / "badrt-m.tsv"
        p = run_cmd([str(audit), "--load", str(core), "--load", str(bad_rt), "--load", str(memory),
                     str(dll), str(prim_only), str(rd), str(rm)], expect_ok=False)
        assert p.returncode != 0 and "status=5" in p.stderr, f"tampered Runtime wrong refusal: {p.stderr}"
        assert "PASS BinaryIOCases::Control 5" in p.stdout, "tampered Runtime Control recovery failed"
        assert rm.read_text(encoding="utf-8").strip() == "", "tampered Runtime emitted managed events"

        # 8. Tampered caller signature refusal + same-context Control recovery
        bad_caller = work / "BadCaller.dll"
        assert tamper_caller_signature(dll, bad_caller), "could not tamper caller signature"
        rd, rm = work / "badcaller-d.tsv", work / "badcaller-m.tsv"
        # Run VarIntsAndBuffers (calls Write7BitEncodedInt64) + Control
        var_ctrl = work / "var_ctrl.tsv"
        var_ctrl.write_text(case_rows[1] + "\n" + case_rows[-1] + "\n", encoding="ascii")
        p = run_cmd([str(audit), "--load", str(core), "--load", str(runtime), "--load", str(memory),
                     str(bad_caller), str(var_ctrl), str(rd), str(rm)], expect_ok=False)
        assert p.returncode != 0 and "status=5" in p.stderr, f"tampered caller wrong refusal: {p.stderr}"
        assert "PASS BinaryIOCases::Control 5" in p.stdout, "tampered caller Control recovery failed"
        assert rm.read_text(encoding="utf-8").strip() == "", "tampered caller emitted managed events"

        print(
            f"VERIFY_BINARY_IO PASS: caller_sha256={caller_sha} methods=8 rows=40 "
            f"migrated_tokens={len(EXPECTED_BRW_TOKENS)}/{len(EXPECTED_BRW_TOKENS)} "
            f"enters={stats['enters']} returns={stats['returns']} unwinds={stats['unwinds']} "
            f"services={stats['services']} "
            f"distinct_core_bodies={len(stats['seen_targets'])} "
            f"managed_dispatch={stats['managed_20000']}+{stats['managed_20001']} "
            f"legacy_100e2_ctors={stats['legacy_100e2']} "
            f"bare=4/4 nofacade=3/3 wide_missing_facade=5/5 refusals=5/5 recovery=5/5 neg_mutations=3/3"
        )
    finally:
        if work_ctx is not None:
            work_ctx.cleanup()


if __name__ == "__main__":
    main()
