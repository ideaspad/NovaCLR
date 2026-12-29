"""TASK-044/054 (.NET 10.0.14 x64): Differential & audit verification for
System.IO.StreamReader & System.IO.StreamWriter executed via original CoreLib IL.
"""
import argparse
import hashlib
import json
import subprocess
import sys
import tempfile
from pathlib import Path

SDK = "10.0.403"
FX = "10.0.14"
CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
INPUTS = (0, 1, -1, -2147483648, 2147483647)

REQUIRED_CORE_TARGETS = {
    "System.IO.StreamReader::.ctor",
    "System.IO.StreamReader::get_BaseStream",
    "System.IO.StreamReader::get_CurrentEncoding",
    "System.IO.StreamReader::get_EndOfStream",
    "System.IO.StreamReader::DiscardBufferedData",
    "System.IO.StreamReader::Peek",
    "System.IO.StreamReader::Read",
    "System.IO.StreamReader::ReadSpan",
    "System.IO.StreamReader::ReadBlock",
    "System.IO.StreamReader::ReadLine",
    "System.IO.StreamReader::ReadToEnd",
    "System.IO.StreamReader::ReadBuffer",
    "System.IO.StreamReader::DetectEncoding",
    "System.IO.StreamReader::IsPreamble",
    "System.IO.StreamReader::Close",
    "System.IO.StreamReader::Dispose",
    "System.IO.StreamReader+NullStreamReader::ReadLine",
    "System.IO.StreamReader+NullStreamReader::ReadToEnd",
    "System.IO.StreamWriter::.ctor",
    "System.IO.StreamWriter::get_BaseStream",
    "System.IO.StreamWriter::get_AutoFlush",
    "System.IO.StreamWriter::set_AutoFlush",
    "System.IO.StreamWriter::get_Encoding",
    "System.IO.StreamWriter::Flush",
    "System.IO.StreamWriter::Write",
    "System.IO.StreamWriter::WriteLine",
    "System.IO.StreamWriter::WriteSpan",
    "System.IO.StreamWriter::Close",
    "System.IO.StreamWriter::Dispose",
    "System.IO.StreamWriter+NullStreamWriter::Write",
    "System.IO.TextReader::Dispose",
    "System.IO.TextWriter::Dispose",
    "System.IO.TextWriter::get_NewLine",
    "System.IO.TextWriter::set_NewLine",
    "System.IO.TextWriter::Write",
    "System.IO.TextWriter::WriteLine",
    "System.Text.ValueStringBuilder::Grow",
    "System.Text.ValueStringBuilder::Dispose",
    "System.IO.MemoryStream::Read",
    "System.IO.MemoryStream::Write",
    "System.IO.MemoryStream::Dispose",
    "System.SpanHelpers::Memmove",
}
REQUIRED_SERVICES = {"System.SR::GetResourceString"}


def sha256_file(p: Path) -> str:
    return hashlib.sha256(p.read_bytes()).hexdigest()


def run_cmd(cmd, expect_ok=True):
    p = subprocess.run(cmd, capture_output=True, text=True)
    if expect_ok and p.returncode != 0:
        raise AssertionError(f"Command failed rc={p.returncode}: {cmd}\nSTDOUT:\n{p.stdout}\nSTDERR:\n{p.stderr}")
    return p


def compile_cases(cs_path: Path, work: Path):
    sdk_line, = [l for l in subprocess.check_output(["dotnet", "--list-sdks"], text=True).splitlines()
                 if l.startswith(f"{SDK} [")]
    sdk_root = Path(sdk_line[len(SDK) + 2:-1])
    csc = sdk_root / SDK / "Roslyn/bincore/csc.dll"
    refs = sdk_root.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    all_refs = [f"-r:{p}" for p in sorted(refs.glob("*.dll"))]
    driver = work / "Driver.cs"
    driver.write_text("""
using System;
using System.Reflection;
public static class Driver {
    public static int Main() {
        int[] xs = { 0, 1, -1, int.MinValue, int.MaxValue };
        foreach (var m in typeof(StreamTextCases).GetMethods(BindingFlags.Public | BindingFlags.Static)) {
            Console.Write("StreamTextCases\\t" + m.Name);
            foreach (int x in xs) Console.Write("\\t" + (int)m.Invoke(null, new object[] { x })!);
            Console.WriteLine();
        }
        return 0;
    }
}
""", encoding="utf-8")
    dll = work / "StreamTextCases.dll"
    run_cmd(["dotnet", str(csc), "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
             "-optimize+", "-deterministic+", "-debug-", "-target:exe", f"-out:{dll}",
             *all_refs, str(cs_path), str(driver)])
    (work / "StreamTextCases.runtimeconfig.json").write_text(
        json.dumps({"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}),
        encoding="utf-8")
    oracle = subprocess.check_output(["dotnet", "--fx-version", FX, str(dll)], text=True)
    cases = work / "cases.tsv"
    cases.write_text(oracle, encoding="ascii")
    return dll, cases, oracle.strip().splitlines()


def parse_events(managed_path: Path, dispatch_path: Path, caller_sha: str):
    enters = returns = unwinds = services = 0
    frames = []
    seen_targets = set()
    seen_tokens = set()
    service_targets = set()
    for line in managed_path.read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        ps = line.split("\t")
        assert len(ps) in (8, 9), f"malformed managed.tsv line: {line}"
        from_sha, to_sha, to_tok, to_name = ps[1], ps[5], ps[6], ps[7]
        stage = ps[8] if len(ps) == 9 else "service"
        assert from_sha in (caller_sha, CORE_SHA), f"unexpected caller sha: {from_sha}"
        assert to_sha == CORE_SHA, f"unexpected target sha: {to_sha}"
        frame = tuple(ps[:8])
        if stage in ("return", "unwind"):
            assert frames and frames.pop() == frame, f"unmatched frame exit: {line}"
        if stage == "enter":
            frames.append(frame)
            seen_targets.add(to_name)
            seen_tokens.add(to_tok.upper())
            enters += 1
        elif stage == "return":
            returns += 1
        elif stage == "unwind":
            unwinds += 1
        elif stage in ("service", ""):
            service_targets.add(to_name)
            services += 1
        else:
            raise AssertionError(f"unknown stage: {stage}")
    assert not frames and enters > 0 and enters == returns + unwinds, f"unbalanced trace: enter={enters} return={returns} unwind={unwinds}"

    d_20000 = d_20001 = legacy_100e2_allowed = 0
    # Allowed unpaired 100E2 IDs: MemoryStream ctors (0), StreamOp::Close (B), TextReader/TextWriter Synchronized (6C / C8)
    unpaired_ok_100e2 = {"00000000", "0000000B", "0000006C", "000000C8"}
    managed_sites = set()
    raw_100e2 = []
    for line in dispatch_path.read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        ps = line.split("\t")
        assert len(ps) == 6, f"malformed dispatch.tsv line: {line}"
        site_key = (ps[-1].upper(), ps[1].upper())
        code_u = ps[2].upper()
        op_id = ps[3].upper()
        if code_u == "20000":
            d_20000 += 1
            managed_sites.add(site_key)
        elif code_u == "20001":
            d_20001 += 1
            managed_sites.add(site_key)
        elif code_u == "100E2":
            raw_100e2.append((site_key, op_id, line))
    assert d_20000 and d_20001, "missing managed call or exception dispatch"
    for site_key, op_id, line in raw_100e2:
        op_val = int(op_id, 16)
        # StreamReader/StreamWriter-specific TextStreamOp (5200..5205 = 0x1450..0x1455) must NEVER hit 100E2!
        assert not (0x1450 <= op_val <= 0x1455), f"legacy StreamReader/StreamWriter TextStreamOp 100E2: {line}"
        if op_id in unpaired_ok_100e2:
            legacy_100e2_allowed += 1
        elif site_key in managed_sites:
            # Dual-dispatched TextReader/TextWriter Builtin::IoRecord site that ran LinkedStreamText IL (confirmed by 20000/20001 at same site)
            pass
        else:
            raise AssertionError(f"unpaired legacy 100E2 dispatch id={op_id} in line: {line}")
    return {
        "enters": enters,
        "returns": returns,
        "unwinds": unwinds,
        "services": services,
        "seen_targets": seen_targets,
        "seen_tokens": seen_tokens,
        "service_targets": service_targets,
        "managed_20000": d_20000,
        "managed_20001": d_20001,
        "legacy_100e2_allowed": legacy_100e2_allowed,
    }


def negative_trace_mutations(m_path: Path, d_path: Path, caller_sha: str, work: Path):
    m_lines = m_path.read_text(encoding="utf-8").splitlines()
    d_lines = d_path.read_text(encoding="utf-8").splitlines()

    # 1. Drop one return -> must fail balance check
    m1 = work / "neg_drop_ret.tsv"
    dropped = False
    out1 = []
    for l in m_lines:
        if not dropped and l.endswith("\treturn"):
            dropped = True
            continue
        out1.append(l)
    m1.write_text("\n".join(out1) + "\n", encoding="utf-8")
    try:
        parse_events(m1, d_path, caller_sha)
        raise RuntimeError("neg_drop_ret was not caught")
    except AssertionError:
        pass

    # Use an already paired site to test the explicit legacy TextStreamOp guard.
    paired = next(l.split("\t") for l in d_lines if "\t20000\t" in l)
    d2 = work / "neg_legacy_100e2.tsv"
    for op in (0x1450, 0x1455):
        paired[2:4] = ["100E2", f"{op:08X}"]
        d2.write_text("\n".join([*d_lines, "\t".join(paired)]) + "\n", encoding="utf-8")
        try:
            parse_events(m_path, d2, caller_sha)
            raise RuntimeError("neg_legacy_100e2 was not caught")
        except AssertionError as exc:
            assert "legacy StreamReader/StreamWriter TextStreamOp" in str(exc), str(exc)

    # 3. Tamper CoreLib SHA-256 in managed.tsv -> must be caught
    m3 = work / "neg_bad_sha.tsv"
    m3.write_text(m_lines[0].replace(CORE_SHA, "0" * 64) + "\n" + "\n".join(m_lines[1:]) + "\n", encoding="utf-8")
    try:
        parse_events(m3, d_path, caller_sha)
        raise RuntimeError("neg_bad_sha was not caught")
    except AssertionError:
        pass


def tamper_caller_signature(src_dll: Path, dst_dll: Path) -> bool:
    data = bytearray(src_dll.read_bytes())
    # Corrupt StreamReader::DiscardBufferedData MemberRef name ("DiscardBufferedData\0") in caller #Strings heap
    needle = b"DiscardBufferedData\x00"
    pos = data.find(needle)
    if pos < 0:
        return False
    data[pos] = ord("X")
    dst_dll.write_bytes(bytes(data))
    return True


def verify_partial_loads(plain, audit, core, dll, case_rows, work):
    bare_rows = [row for row in case_rows if row.split("\t")[1] != "ErrorSemanticsAndRecovery"]
    assert len(bare_rows) == 7
    rows = {row.split("\t")[1]: row for row in bare_rows}
    ok = ["ReaderProperties", "Control"]
    for label, deps, cases in [("bare", [], bare_rows), ("no-facade", ["--load", core], [rows[n] for n in ok])]:
        td, tm = work / f"{label}-d.tsv", work / f"{label}-m.tsv"
        fixture = work / f"{label}.tsv"
        fixture.write_text("\n".join(cases) + "\n", encoding="ascii")
        for host, extra in [(plain, []), (audit, [td, tm])]:
            p = run_cmd([host, *deps, dll, fixture, *extra])
            assert not p.stderr and all("PASS StreamTextCases::" + r.split("\t")[1] + " 5" in p.stdout for r in cases)
        assert not tm.read_bytes(), f"{label} must emit 0 managed events"

    # Pin the precise failing sites for this SDK and source. In the CoreLib-only
    # profile the wide Encoding and shared TextWriter binders require System.Runtime.
    rejected = {
        "BasicReadWriteAndProperties": ("06000001", "003B", "assembly: missing identity"),
        "BomDetectionAndSwitching": ("06000002", "0033", "missing StringWriter CoreLib dependency"),
        "MultiChunkRefillAndLineEndings": ("06000003", "0024", "missing StringWriter CoreLib dependency"),
        "LeaveOpenAndNullStreams": ("06000004", "0039", "missing StringWriter CoreLib dependency"),
        "GcRootsAndSurvival": ("06000006", "001E", "missing StringWriter CoreLib dependency"),
    }
    assert set(rows) == set(rejected) | set(ok)
    fixture = work / "missing_facade.tsv"
    fixture.write_text("\n".join(rows[n] for n in [*rejected, "Control"]) + "\n", encoding="ascii")
    td, tm = work / "missing_facade-d.tsv", work / "missing_facade-m.tsv"
    for host, extra in [(plain, []), (audit, [td, tm])]:
        p = run_cmd([host, "--load", core, dll, fixture, *extra], expect_ok=False)
        assert p.returncode == 1 and "PASS StreamTextCases::Control 5" in p.stdout, (p.stdout, p.stderr)
        errors = p.stderr.splitlines()
        assert len(errors) == 2 * len(INPUTS) * len(rejected), errors
        for name, (token, il, reason) in rejected.items():
            for value in INPUTS:
                line = errors.pop(0)
                assert line.startswith(f"StreamTextCases::{name} input={value} expected="), line
                assert line.endswith(" actual=-2147483648 status=5"), line
                detail = errors.pop(0)
                assert f"invoke: 0x{token} IL_{il}: {reason}" in detail, detail
    assert not tm.read_bytes(), "managed execution before dependency refusal"
    trace = td.read_text(encoding="utf-8")
    assert all(f"StreamTextCases::{name}" not in trace for name in rejected), trace


def stream_dispatch(path):
    # Encoding internals emit extra instructions only in the audit build.
    # The text stream bridge emits the same successful and faulting root calls
    # under both trace configurations.
    lines = []
    for line in path.read_text(encoding="utf-8").splitlines():
        cols = line.split("\t")
        assert len(cols) == 6, line
        if cols[0].startswith(("System.IO.StreamReader", "System.IO.StreamWriter",
                               "System.IO.TextReader", "System.IO.TextWriter")) and cols[2] in ("20000", "20001"):
            lines.append(line)
    assert lines and any("\t20001\t" in line for line in lines), "missing stream dispatch"
    return lines


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--plain", type=Path, required=True)
    ap.add_argument("--native", type=Path)
    ap.add_argument("--audit", type=Path, required=True)
    ap.add_argument("--runtime", type=Path, default=Path(r"C:\Program Files\dotnet\shared\Microsoft.NETCore.App\10.0.14"))
    args = ap.parse_args()

    plain, audit = args.plain.resolve(), args.audit.resolve()
    core = args.runtime / "System.Private.CoreLib.dll"
    runtime = args.runtime / "System.Runtime.dll"
    memory = args.runtime / "System.Memory.dll"
    assert sha256_file(core) == CORE_SHA, "CoreLib SHA-256 drift"

    cs_path = Path(__file__).resolve().parent / "StreamTextCases.cs"
    with tempfile.TemporaryDirectory(prefix="z836_verify_") as td:
        work = Path(td)
        dll, cases, case_rows = compile_cases(cs_path, work)
        caller_sha = sha256_file(dll)
        assert len(case_rows) == 8, f"expected 8 methods, got {len(case_rows)}"

        # 1. Dual-host forward load order
        fwd_plain = run_cmd([str(plain), "--load", str(core), "--load", str(runtime), "--load", str(memory), str(dll), str(cases)])
        fwd_d, fwd_m = work / "fwd-d.tsv", work / "fwd-m.tsv"
        fwd_audit = run_cmd([str(audit), "--load", str(core), "--load", str(runtime), "--load", str(memory),
                             str(dll), str(cases), str(fwd_d), str(fwd_m)])
        assert fwd_plain.stdout == fwd_audit.stdout, "plain vs audit stdout mismatch"

        if args.native:
            native = run_cmd([str(args.native), "--load", str(core), "--load", str(runtime), "--load", str(memory),
                              str(dll), str(cases), str(work / "native-d.tsv")])
            assert native.stdout == fwd_plain.stdout, "native vs plain stdout mismatch"
            assert stream_dispatch(work / "native-d.tsv") == stream_dispatch(fwd_d), "native vs audit stream mismatch"

        # 2. Reverse load order
        rev_plain = run_cmd([str(plain), "--load", str(memory), "--load", str(runtime), "--load", str(core), str(dll), str(cases)])
        rev_d, rev_m = work / "rev-d.tsv", work / "rev-m.tsv"
        rev_audit = run_cmd([str(audit), "--load", str(memory), "--load", str(runtime), "--load", str(core),
                             str(dll), str(cases), str(rev_d), str(rev_m)])
        assert rev_plain.stdout == fwd_plain.stdout, "reverse plain stdout mismatch"
        assert rev_audit.stdout == fwd_audit.stdout, "reverse audit stdout mismatch"
        assert fwd_d.read_bytes() == rev_d.read_bytes(), "forward vs reverse dispatch.tsv mismatch"
        # Compare all managed frame & service lines (excluding SpanHelpers::Memmove internal Unsafe pointer-order direction steps)
        norm_m = lambda p: [l for l in p.read_text(encoding="utf-8").splitlines()
                            if not ("\t06001EAB\t" in l and "System.Runtime.CompilerServices.Unsafe::" in l)]
        assert norm_m(fwd_m) == norm_m(rev_m), "forward vs reverse managed.tsv mismatch"

        # 3. Full trace audit & CoreLib target coverage
        stats = parse_events(fwd_m, fwd_d, caller_sha)
        parse_events(rev_m, rev_d, caller_sha)
        missing = sorted(REQUIRED_CORE_TARGETS - stats["seen_targets"])
        assert not missing, f"Missing expected CoreLib IL targets: {missing}"
        assert REQUIRED_SERVICES <= stats["service_targets"], "missing resource service"
        assert stats["unwinds"] > 0, "expected real exception unwinds"

        # 4. Negative trace mutations (4/4 caught)
        negative_trace_mutations(fwd_m, fwd_d, caller_sha, work)

        verify_partial_loads(plain, audit, core, dll, case_rows, work)

        # 6. Dependency & tamper refusals (5/5 status=5, 0 managed events, same-context Control recovery)
        basic_ctrl = work / "basic_ctrl.tsv"
        basic_ctrl.write_text(case_rows[0] + "\n" + case_rows[-1] + "\n", encoding="ascii")

        # 6a. runtime-only (missing CoreLib)
        # 6b. dup-core (duplicate CoreLib)
        for label, deps, expect_msg in [
            ("runtime-only", [runtime], "incomplete text stream dependencies"),
            ("dup-core", [core, core, runtime, memory], ""),
        ]:
            rd, rm = work / f"{label}-d.tsv", work / f"{label}-m.tsv"
            for host_exe, extra in [(plain, []), (audit, [str(rd), str(rm)])]:
                p = run_cmd([str(host_exe), *(x for d in deps for x in ("--load", str(d))), str(dll), str(basic_ctrl), *extra], expect_ok=False)
                assert p.returncode != 0 and "status=5" in p.stderr and (not expect_msg or expect_msg in p.stderr), f"{label} wrong refusal: {p.stderr}"
                assert "PASS StreamTextCases::Control 5" in p.stdout, f"{label} Control recovery failed: {p.stdout}"
            assert rm.read_text(encoding="utf-8").strip() == "", f"{label} emitted managed events"

        # 6c. Tampered CoreLib
        bad_core = work / "System.Private.CoreLib.dll"
        cbytes = bytearray(core.read_bytes())
        cbytes[-1] ^= 0x5A
        bad_core.write_bytes(bytes(cbytes))
        rd, rm = work / "badcore-d.tsv", work / "badcore-m.tsv"
        p = run_cmd([str(audit), "--load", str(bad_core), "--load", str(runtime), "--load", str(memory),
                     str(dll), str(basic_ctrl), str(rd), str(rm)], expect_ok=False)
        assert p.returncode != 0 and "status=5" in p.stderr, f"tampered CoreLib wrong refusal: {p.stderr}"
        assert "PASS StreamTextCases::Control 5" in p.stdout, "tampered CoreLib Control recovery failed"
        assert rm.read_text(encoding="utf-8").strip() == "", "tampered CoreLib emitted managed events"

        # 6d. Tampered System.Runtime forwarder
        bad_rt = work / "System.Runtime.dll"
        rbytes = bytearray(runtime.read_bytes())
        pos = rbytes.find(b"StreamWriter\x00")
        assert pos > 0
        rbytes[pos] = ord("X")
        bad_rt.write_bytes(bytes(rbytes))
        rd, rm = work / "badrt-d.tsv", work / "badrt-m.tsv"
        p = run_cmd([str(audit), "--load", str(core), "--load", str(bad_rt), "--load", str(memory),
                     str(dll), str(basic_ctrl), str(rd), str(rm)], expect_ok=False)
        assert p.returncode != 0 and "status=5" in p.stderr, f"tampered Runtime wrong refusal: {p.stderr}"
        assert "PASS StreamTextCases::Control 5" in p.stdout, "tampered Runtime Control recovery failed"
        assert rm.read_text(encoding="utf-8").strip() == "", "tampered Runtime emitted managed events"

        # 6e. Tampered caller MemberRef
        bad_caller = work / "BadCaller.dll"
        assert tamper_caller_signature(dll, bad_caller)
        rd, rm = work / "badcaller-d.tsv", work / "badcaller-m.tsv"
        p = run_cmd([str(audit), "--load", str(core), "--load", str(runtime), "--load", str(memory),
                     str(bad_caller), str(basic_ctrl), str(rd), str(rm)], expect_ok=False)
        assert p.returncode != 0 and "status=5" in p.stderr, f"tampered caller wrong refusal: {p.stderr}"
        assert "PASS StreamTextCases::Control 5" in p.stdout, "tampered caller Control recovery failed"
        assert rm.read_text(encoding="utf-8").strip() == "", "tampered caller emitted managed events"

        print(
            f"VERIFY_STREAM_TEXT PASS: caller_sha256={caller_sha} methods=8 rows=40 "
            f"required_targets={len(REQUIRED_CORE_TARGETS)}/{len(REQUIRED_CORE_TARGETS)} "
            f"enters={stats['enters']} returns={stats['returns']} unwinds={stats['unwinds']} "
            f"resource_service=1/1 services={stats['services']} distinct_core_il_names={len(stats['seen_targets'])} "
            f"distinct_tokens={len(stats['seen_tokens'])} "
            f"managed_dispatch={stats['managed_20000']}+{stats['managed_20001']} "
            f"allowed_100e2={stats['legacy_100e2_allowed']} "
            f"bare=7/7 no_facade=2/2 missing_facade_refusals=25/25 refusals=5/5 recovery=5/5 neg_mutations=4/4"
        )


if __name__ == "__main__":
    main()
