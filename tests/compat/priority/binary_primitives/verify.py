"""TASK-039/031/054. Verify System.Buffers.Binary.BinaryPrimitives via original .NET 10.0.14 CoreLib IL.

Run with --native priority_plain.exe --audit bcl_audit_host.exe.
Verifies all 116 scalar and byte-span BinaryPrimitives overloads, PE-verified original IL traces,
zero legacy native fallbacks on migrated calls, reverse load order determinism, negative trace
mutations, bare-load standalone compatibility, partial/tampered refusals, and same-context recovery.
"""

import argparse
from collections import Counter
from contextlib import closing
from hashlib import sha256
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
STAGE = HERE.parents[3]
sys.path.insert(0, str(STAGE / "tests/compat/priority"))
from method_delegate.verify import CORE_SHA, FX, INPUTS, SDK, Image, check, run

METHODS = (
    "ReverseSmall", "ReverseInt3264", "ReverseNativeWide",
    "Int16Span", "UInt16Span", "Int32Span", "UInt32Span",
    "Int64Span", "UInt64Span", "IntPtrSpan", "UIntPtrSpan",
    "SingleSpan", "DoubleSpan", "HalfSpan",
    "Int128Span", "UInt128Span",
    "StackAllocSlices", "ShortSpanParamNameAndRecovery", "GcRootsAndSubslices",
)

# Pinned .NET 10.0.14 CoreLib MethodDef tokens for helpers and VM services.
ROTATE_LEFT, ROTATE_RIGHT = "06002D06", "06002D09"
MM_READ, MM_TRY_READ, MM_WRITE, MM_TRY_WRITE = "06007BBD", "06007BBE", "06007BBF", "06007BC0"
MM_GETREF_SPAN, MM_GETREF_ROSPAN = "06007BAE", "06007BAF"
SPAN_LEN, ROSPAN_LEN = "06001E7A", "06001CDA"
THROW_AOOR, GET_ARG_NAME, AOOR_CTOR = "06002475", "060024BD", "06000C9F"
IS_REF_CONTAINS = "06008134"
UNSAFE_READ_UNALIGNED, UNSAFE_WRITE_UNALIGNED, UNSAFE_BITCAST = "06008379", "0600837B", "06008369"
BC_D2L, BC_L2D, BC_S2I, BC_I2S = "06000D49", "06000D4A", "06000D4B", "06000D4C"
BC_H2S, BC_S2H, HALF_CTOR = "06000D4D", "06000D4E", "06001472"
I128_CTOR, I128_LO, I128_HI = "0600177C", "0600177D", "0600177E"
U128_CTOR, U128_LO, U128_HI = "06002900", "06002901", "06002902"

ALLOWED_SERVICES = {
    IS_REF_CONTAINS,
    UNSAFE_READ_UNALIGNED,
    UNSAFE_WRITE_UNALIGNED,
    UNSAFE_BITCAST,
    AOOR_CTOR,
}


def collect_bp_roots(core):
    """Collect the exact 116 migrated BinaryPrimitives CoreLib MethodDef tokens."""
    roots = set()
    for r in range(1, core.counts[6] + 1):
        tok = f"06{r:06X}"
        m = core.method(tok)
        if m.owner != "System.Buffers.Binary.BinaryPrimitives":
            continue
        if m.name == "ReverseEndianness":
            # Exclude internal char helper (flags=0x93) and span overloads (arity 2).
            if m.flags == 0x96 and m.impl == 0x100:
                roots.add(tok)
        elif (m.name.startswith(("Read", "TryRead", "Write", "TryWrite")) and
              m.name.endswith(("LittleEndian", "BigEndian"))):
            roots.add(tok)
    check(len(roots) == 116, f"expected 116 migrated BinaryPrimitives tokens, got {len(roots)}")
    return roots


def prepare(work, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Memory")
    run(work, "dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
        "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+", "-target:exe",
        "-out:BinaryPrimitivesCases.dll", *(f"-r:{refs / (name + '.dll')}" for name in libs),
        cases / "BinaryPrimitivesCases.cs")
    options = {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}
    (work / "BinaryPrimitivesCases.runtimeconfig.json").write_text(
        json.dumps({"runtimeOptions": options}), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "BinaryPrimitivesCases.dll")
    check(len(rows) == len(METHODS), f"missing .NET method: {len(rows)} vs {len(METHODS)}")
    for name, line in zip(METHODS, rows):
        owner, method, *answers = line.split("\t")
        check((owner, method, len(answers)) == ("BinaryPrimitivesCases", name, len(INPUTS)),
              f"wrong reference shape: {line}")
        # Verify ShortSpanParamNameAndRecovery never hit any negative sentinel or wrong ParamName bit.
        if name == "ShortSpanParamNameAndRecovery":
            for v in map(int, answers):
                check(v not in (-1, -2, -3, -4, -5, -6, -7), f"reference sentinel failure: {v}")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    fx = sdk.parent / "shared/Microsoft.NETCore.App" / FX
    core = fx / "System.Private.CoreLib.dll"
    runtime = fx / "System.Runtime.dll"
    memory = fx / "System.Memory.dll"
    check(sha256(core.read_bytes()).hexdigest() == CORE_SHA, "unexpected CoreLib")
    return core, runtime, memory


def verify_trace(managed_text, dispatch_text, app, core, bp_roots):
    stack, roots, expected_dispatch = [], [], []
    events = Counter()
    seen_roots = set()
    for line in managed_text.splitlines():
        row = line.split("\t")
        entry, source, caller, site, operand, dest, token, name, phase = row
        if not stack and token not in bp_roots:
            continue
        target = core.method(token)
        check(dest == core.sha and name == target.full_name and target.ordinary_il(),
              f"wrong target image or body: {row}")
        if phase in ("return", "unwind"):
            check(stack and stack.pop() == row[:-1], f"unbalanced frame: {row}")
            if not stack:
                roots.append((entry, token, phase))
                code = "20000" if phase == "return" else "20001"
                expected_dispatch.append(
                    ([entry, site, "28", operand, entry, caller],
                     [name, site, code, token, entry, caller])
                )
            continue
        if not stack:
            check(source == app.sha and app.method(caller).full_name == entry and phase == "enter",
                  f"unexpected root: {row}")
            opcode, (member, _, _) = app.site(caller, site, operand)
            check(opcode.startswith("28") and member == target.name and operand.startswith("0A"),
                  f"wrong app call site: {row}")
            parent, _, _ = app.row(10, int(operand[2:], 16))
            scope, typ, namespace = app.row(1, parent >> 3)
            check(parent & 7 == 1 and scope & 3 == 2 and
                  app.string(app.row(35, scope >> 2)[6]) == "System.Memory" and
                  app.string(namespace) + "." + app.string(typ) == "System.Buffers.Binary.BinaryPrimitives",
                  f"incorrect TypeRef: {row}")
            seen_roots.add(token)
        else:
            check(entry == stack[-1][0] and source == core.sha and caller == stack[-1][6],
                  f"wrong nested parent: {row}")
            if phase == "throw":
                check(caller == token == THROW_AOOR and site == "IL_000B" and operand == "00000000" and
                      target.code[11] == 0x7a, f"wrong throw site: {row}")
            else:
                _, (member, sig, _) = core.site(caller, site, operand)
                check(member == target.name and sig == target.signature.hex(),
                      f"wrong CoreLib edge: {row} vs {(member, sig)}")
        if phase == "enter":
            stack.append(row[:-1])
        elif phase == "service":
            check(token in ALLOWED_SERVICES, f"unexpected VM service: {row}")
        else:
            check(phase == "throw" and token == THROW_AOOR, f"unexpected phase: {row}")
        events[phase, token] += 1

    check(not stack, f"unclosed frames: {stack}")
    missing_roots = sorted(bp_roots - seen_roots)
    check(not missing_roots, f"not all 116 BinaryPrimitives MethodDefs executed: missing {missing_roots[:10]}")

    # Check every key CoreLib helper actually executed as real CoreLib IL.
    for helper in (ROTATE_LEFT, ROTATE_RIGHT, MM_READ, MM_TRY_READ, MM_WRITE, MM_TRY_WRITE,
                   MM_GETREF_SPAN, MM_GETREF_ROSPAN, SPAN_LEN, ROSPAN_LEN,
                   THROW_AOOR, GET_ARG_NAME, BC_D2L, BC_L2D, BC_S2I, BC_I2S,
                   BC_H2S, BC_S2H, HALF_CTOR, I128_CTOR, I128_LO, I128_HI,
                   U128_CTOR, U128_LO, U128_HI):
        check(events["enter", helper] > 0, f"expected CoreLib helper {helper} to execute")
    check(events["throw", THROW_AOOR] == 30, f"expected 30 throws, got {events['throw', THROW_AOOR]}")
    check(events["service", AOOR_CTOR] == 30, f"expected 30 AOOR ctors, got {events['service', AOOR_CTOR]}")
    check(events["enter", GET_ARG_NAME] == 30, f"expected 30 GetArgumentName calls, got {events['enter', GET_ARG_NAME]}")

    # Verify dispatch.tsv: 1-to-1 with managed.tsv roots AND zero legacy 10087 BinaryPrimitives calls.
    records = [line.split("\t") for line in dispatch_text.splitlines()]
    observed = [(prev, row) for prev, row in zip(records, records[1:])
                if row[2] in ("20000", "20001") and row[3] in bp_roots]
    check(observed == expected_dispatch,
          f"dispatch mismatch: observed={len(observed)} expected={len(expected_dispatch)}")
    # In binary.h: BinaryOp::Reverse=5, Read=6, TryRead=7, Write=8, TryWrite=9 (high 16 bits).
    # Verify ZERO legacy 10087 dispatches for any migrated BinaryPrimitives operation!
    legacy_migrated = [row for row in records if row[2] == "10087" and int(row[3], 16) >> 16 in (5, 6, 7, 8, 9)]
    check(not legacy_migrated, f"unexpected legacy native BinaryPrimitives dispatches: {legacy_migrated[:5]}")
    return len(roots), len(seen_roots), sum(events.values())


def verify_negative_mutations(managed_text, dispatch_text, app, core, bp_roots):
    # 1. Drop a return line -> unbalanced frame must fail.
    lines = managed_text.splitlines()
    for i, line in enumerate(lines):
        if line.endswith("\treturn"):
            mutated = "\n".join(lines[:i] + lines[i + 1:])
            break
    failed = False
    try:
        verify_trace(mutated, dispatch_text, app, core, bp_roots)
    except ValueError:
        failed = True
    check(failed, "mutation 1 (dropped return) should have failed")

    # 2. Inject a legacy native 10087 dispatch with op=Read (00060800) -> must fail.
    bad_dispatch = dispatch_text + "BinaryPrimitivesCases::Int32Span\tIL_0000\t10087\t00060800\tBinaryPrimitivesCases::Int32Span\t06000006\n"
    failed = False
    try:
        verify_trace(managed_text, bad_dispatch, app, core, bp_roots)
    except ValueError:
        failed = True
    check(failed, "mutation 2 (injected legacy 10087) should have failed")

    # 3. Tamper a CoreLib service token to an unauthorized method -> must fail.
    bad_service = managed_text.replace(f"\t{UNSAFE_READ_UNALIGNED}\t", f"\t{ROTATE_LEFT}\t", 1)
    failed = False
    try:
        verify_trace(bad_service, dispatch_text, app, core, bp_roots)
    except ValueError:
        failed = True
    check(failed, "mutation 3 (tampered service token) should have failed")


def run_expect_failure(work, host, args, dll, tsv, logs, expect_pass, expect_fail_prefix, expect_reason):
    proc = subprocess.run([host, *args, dll, tsv, *logs], cwd=work, capture_output=True, text=True, timeout=180)
    check(proc.returncode == 1, f"expected rc=1 for {args}, got {proc.returncode}: stdout={proc.stdout} stderr={proc.stderr}")
    out_lines = proc.stdout.splitlines()
    for p in expect_pass:
        check(p in out_lines, f"missing expected recovery pass {p!r} in {out_lines}")
    err_lines = proc.stderr.splitlines()
    check(any(expect_fail_prefix in l for l in err_lines), f"missing failure {expect_fail_prefix!r} in {err_lines}")
    check(any(expect_reason in l for l in err_lines), f"missing reason {expect_reason!r} in {err_lines}")


def verify_profiles(work, native, audit, core, runtime, memory, app):
    all_rows = (work / "cases.tsv").read_text(encoding="ascii").splitlines()
    row_map = {r.split("\t")[1]: r for r in all_rows}
    two_tsv = work / "two.tsv"
    two_tsv.write_text(row_map["ReverseInt3264"] + "\n" + row_map["Int32Span"] + "\n", encoding="ascii")

    # 1. Standalone bare-load (no framework DLLs): must succeed with 0 managed events.
    bare_out = run(work, audit, "BinaryPrimitivesCases.dll", two_tsv, "bare-d.tsv", "bare-m.tsv")
    check(bare_out == [
        "PASS BinaryPrimitivesCases::ReverseInt3264 5",
        "PASS BinaryPrimitivesCases::Int32Span 5",
        "NovaCLR priority methods=2 rows=10 exceptions=0",
    ] and not (work / "bare-m.tsv").read_bytes(), f"unexpected bare-load result: {bare_out}")

    # 2. Tampered caller signature (ReverseEndianness(long) sig 00 01 0a 0a -> 00 01 0a 0b) + same-context recovery.
    rev_sig_off = None
    for i in range(1, app.counts[10] + 1):
        _, name, sig = app.row(10, i)
        if app.string(name) == "ReverseEndianness" and app.blob(sig).hex() == "00010a0a":
            rev_sig_off = app.streams["#Blob"][0] + sig
            break
    check(rev_sig_off is not None, "could not locate ReverseEndianness(long) MemberRef")
    wrong_bytes = bytearray((work / "BinaryPrimitivesCases.dll").read_bytes())
    check(wrong_bytes[rev_sig_off:rev_sig_off + 5].hex() == "0400010a0a", "unexpected ReverseEndianness blob")
    wrong_bytes[rev_sig_off + 4] = 0x0b  # long -> ulong param mismatch
    wrong_dll = work / "WrongSig.dll"
    wrong_dll.write_bytes(wrong_bytes)
    full_loads = ["--load", core, "--load", runtime, "--load", memory]
    for host in (native, audit):
        run_expect_failure(
            work, host, full_loads, wrong_dll, two_tsv, [],
            expect_pass=["PASS BinaryPrimitivesCases::Int32Span 5"],
            expect_fail_prefix="BinaryPrimitivesCases::ReverseInt3264",
            expect_reason="unsupported MemberRef call",
        )

    # 3. Partial dependency refusals (NO silent fallback to legacy native!):
    #    - CoreLib only -> both ReverseInt3264 and Int32Span refuse
    #    - Runtime only -> both refuse
    #    - Memory only -> both refuse
    #    - Runtime + Memory without CoreLib -> both refuse
    for tag, deps in (
        ("core-only", ["--load", core]),
        ("runtime-only", ["--load", runtime]),
        ("memory-only", ["--load", memory]),
        ("runtime-memory", ["--load", runtime, "--load", memory]),
    ):
        for host, is_audit in ((native, False), (audit, True)):
            logs = [f"{tag}-d.tsv", f"{tag}-m.tsv"] if is_audit else []
            run_expect_failure(
                work, host, deps, "BinaryPrimitivesCases.dll", two_tsv, logs,
                expect_pass=[],
                expect_fail_prefix="BinaryPrimitivesCases::Int32Span",
                expect_reason="incomplete binary primitive dependencies",
            )
            if is_audit:
                check(not (work / f"{tag}-m.tsv").read_bytes(), f"unexpected managed events for {tag}")

    # 4. CoreLib + Memory (no Runtime): Int32Span refuses, ReverseInt3264 PASSES in same context!
    for host in (native, audit):
        run_expect_failure(
            work, host, ["--load", core, "--load", memory], "BinaryPrimitivesCases.dll", two_tsv, [],
            expect_pass=["PASS BinaryPrimitivesCases::ReverseInt3264 5"],
            expect_fail_prefix="BinaryPrimitivesCases::Int32Span",
            expect_reason="incomplete binary primitive dependencies",
        )

    # 5. Tampered CoreLib (1-byte flip changing CoreLib SHA-256) -> clean refusal!
    bad_core_bytes = bytearray(core.read_bytes())
    needle = b"BinaryPrimitives\x00"
    pos = bad_core_bytes.find(needle)
    check(pos > 0, "could not locate BinaryPrimitives string in CoreLib")
    bad_core_bytes[pos] = ord("Z")
    bad_core = work / "TamperedCoreLib.dll"
    bad_core.write_bytes(bad_core_bytes)
    run_expect_failure(
        work, audit, ["--load", bad_core, "--load", runtime, "--load", memory],
        "BinaryPrimitivesCases.dll", two_tsv, ["tampered-core-d.tsv", "tampered-core-m.tsv"],
        expect_pass=[],
        expect_fail_prefix="BinaryPrimitivesCases::ReverseInt3264",
        expect_reason="status=5",
    )
    check(not (work / "tampered-core-m.tsv").read_bytes(), "unexpected managed events for tampered CoreLib")

    # 6. Tampered System.Memory (rename ExportedType BinaryPrimitives -> ZinaryPrimitives) -> clean refusal!
    bad_mem_bytes = bytearray(memory.read_bytes())
    mpos = bad_mem_bytes.find(b"BinaryPrimitives\x00")
    check(mpos > 0, "could not locate BinaryPrimitives in System.Memory")
    bad_mem_bytes[mpos] = ord("Z")
    bad_mem = work / "TamperedMemory.dll"
    bad_mem.write_bytes(bad_mem_bytes)
    run_expect_failure(
        work, audit, ["--load", core, "--load", runtime, "--load", bad_mem],
        "BinaryPrimitivesCases.dll", two_tsv, ["tampered-mem-d.tsv", "tampered-mem-m.tsv"],
        expect_pass=[],
        expect_fail_prefix="BinaryPrimitivesCases::ReverseInt3264",
        expect_reason="status=5",
    )
    check(not (work / "tampered-mem-m.tsv").read_bytes(), "unexpected managed events for tampered System.Memory")


def verify(work, native, audit):
    core, runtime, memory = prepare(work, HERE)
    expected_out = [f"PASS BinaryPrimitivesCases::{m} {len(INPUTS)}" for m in METHODS] + [
        f"NovaCLR priority methods={len(METHODS)} rows={len(METHODS) * len(INPUTS)} exceptions=0"
    ]

    fwd_loads = ["--load", core, "--load", runtime, "--load", memory]
    rev_loads = ["--load", memory, "--load", runtime, "--load", core]
    imp_loads = ["--load", core, "--load", runtime]

    check(run(work, native, *fwd_loads, "BinaryPrimitivesCases.dll", "cases.tsv") == expected_out,
          "priority_plain forward load mismatch")
    check(run(work, native, *rev_loads, "BinaryPrimitivesCases.dll", "cases.tsv") == expected_out,
          "priority_plain reverse load mismatch")
    check(run(work, native, *imp_loads, "BinaryPrimitivesCases.dll", "cases.tsv") == expected_out,
          "priority_plain implicit-memory load mismatch")

    check(run(work, audit, *fwd_loads, "BinaryPrimitivesCases.dll", "cases.tsv",
              "dispatch.tsv", "managed.tsv") == expected_out, "bcl_audit_host forward load mismatch")
    check(run(work, audit, *rev_loads, "BinaryPrimitivesCases.dll", "cases.tsv",
              "dispatch-rev.tsv", "managed-rev.tsv") == expected_out, "bcl_audit_host reverse load mismatch")
    check(run(work, audit, *imp_loads, "BinaryPrimitivesCases.dll", "cases.tsv",
              "dispatch-imp.tsv", "managed-imp.tsv") == expected_out, "bcl_audit_host implicit-memory load mismatch")

    m_fwd = (work / "managed.tsv").read_bytes()
    d_fwd = (work / "dispatch.tsv").read_bytes()
    m_imp = (work / "managed-imp.tsv").read_bytes()
    d_imp = (work / "dispatch-imp.tsv").read_bytes()
    check(m_fwd == (work / "managed-rev.tsv").read_bytes(), "reverse load order changed managed.tsv")
    check(d_fwd == (work / "dispatch-rev.tsv").read_bytes(), "reverse load order changed dispatch.tsv")

    dll = work / "BinaryPrimitivesCases.dll"
    with closing(Image(dll, sha256(dll.read_bytes()).hexdigest())) as app, \
         closing(Image(core, CORE_SHA)) as core_img:
        bp_roots = collect_bp_roots(core_img)
        m_text = m_fwd.decode("ascii")
        d_text = d_fwd.decode("ascii")
        n_roots, n_distinct, n_events = verify_trace(m_text, d_text, app, core_img, bp_roots)
        imp_stats = verify_trace(m_imp.decode("ascii"), d_imp.decode("ascii"), app, core_img, bp_roots)
        check(imp_stats == (n_roots, n_distinct, n_events),
              f"implicit-memory BinaryPrimitives trace stats mismatch: {imp_stats} vs {(n_roots, n_distinct, n_events)}")
        verify_negative_mutations(m_text, d_text, app, core_img, bp_roots)
        verify_profiles(work, native, audit, core, runtime, memory, app)

    print(f"PASS BinaryPrimitivesCases methods={len(METHODS)} rows={len(METHODS)*len(INPUTS)} "
          f"distinct_roots={n_distinct}/116 root_invocations={n_roots} managed_events={n_events} "
          f"legacy_10087=0 reverse_identical=true negative_mutations=3/3 profiles=ok")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    opts = parser.parse_args()
    folder = opts.output.resolve() if opts.output else Path(tempfile.mkdtemp(prefix="nclr-z777-")).resolve()
    folder.mkdir(parents=True, exist_ok=True)
    try:
        verify(folder, opts.native.resolve(strict=True), opts.audit.resolve(strict=True))
    except BaseException:
        print("Retained inputs:", folder, file=sys.stderr)
        raise
    if not opts.output:
        shutil.rmtree(folder)
