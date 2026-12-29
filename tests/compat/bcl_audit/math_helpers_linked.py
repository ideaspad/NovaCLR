"""TASK-034/054 System.Math & System.MathF integer and IEEE-754 helpers via original .NET 10.0.14 CoreLib IL.

python -B tests/compat/bcl_audit/math_helpers_linked.py --hosts HOSTS --runtime FX --out NEW [--baseline FROZEN] [--recovery EXE]
Verifies:
  1. Baseline reproduction on frozenNY20 (legacy 100E5/10096 hits, 0 CoreLib DivRem/SignedBigMul/FMA frames).
  2. Dual-host differential parity (priority_plain == bcl_audit_host) forward & reverse load order vs .NET 10.0.14 oracle.
  3. Full BCL audit verification (linked_events.parse_events + 0 legacy 100E5/10096 + all 27 migrated overloads + negative tamper check).
  4. 10-case refusal & PE-tamper matrix (missing/dup Runtime/CoreLib, version/export/IL/branch/IC/ValueTuple`2 tamper).
  5. Pure C11 public ABI same-handle recovery, unhandled CoreLib physical throw origins, and batch atomicity.
  6. Bare-load standalone compatibility AND linked regression for priority Math21 / Numeric23 / NativeMore DivRem/BigMul/FMA.
"""
import argparse
from collections import Counter
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "tests/compat/bcl_audit"))
sys.path.insert(0, str(REPO / "tools/compat/bcl_audit"))

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from external_cases import build
from linked_events import LinkedFrame, parse_events
from migration import require
from scalar_cases import args, framework


ORACLE_METHODS = [
    "DivRemOutCore",
    "DivRemTupleMath",
    "DivRemTuplePrimitives",
    "BigMulSignedOut",
    "FmaCore",
    "ClampAllPrimitives",
    "AbsAndSignAll",
    "Ieee754Helpers",
    "ExceptionParity",
]

MIGRATED_IL_TOKENS = {
    # 12 System.Math.DivRem
    "06000645", "06000646", "06000647", "06000648", "06000649", "0600064A",
    "0600064B", "0600064C", "0600064D", "0600064E", "0600064F", "06000650",
    # 10 primitive T.DivRem
    "06001D23", "06000DA5", "060015EF", "06002776", "06001681",
    "06002807", "06001713", "06002898", "06001863", "060029EF",
    # Math.BigMul(long, long, out long) + callees
    "0600063F", "0600063E", "06000699",
    # Double/Single.FusedMultiplyAdd
    "0600126E", "06001DF6",
    # ValueTuple`2..ctor
    "06002A7F",
}
MIGRATED_IC_TOKENS = {"06000623", "060006A8"}


def run_dual(hosts, out, label, images, caller, cases_tsv):
    raw = out / f"{label}.raw.tsv"
    man = out / f"{label}.managed.tsv"
    outputs = []
    for host in ("priority_plain", "bcl_audit_host"):
        traces = [raw, man] if host == "bcl_audit_host" else []
        proc = subprocess.run([hosts / f"{host}.exe", *args(images), caller, cases_tsv, *traces],
                              capture_output=True, timeout=180)
        log = proc.stdout + proc.stderr
        (out / f"{label}.{host}.log").write_bytes(log)
        require(b"sentinel overwritten" not in log, f"{label}: sentinel overwritten")
        outputs.append((proc.returncode, log))
    require(outputs[0] == outputs[1], f"{label}: priority_plain vs bcl_audit_host disagreement")
    return outputs[0][0], outputs[0][1].decode("utf-8"), raw, man


def build_caller(out):
    src = (HERE / "MathHelpersCases.cs.in").read_text(encoding="utf-8")
    dll = build(out / "caller", "MathHelpersCases", src, "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                          capture_output=True, timeout=90, check=True)
    oracle = out / "oracle.tsv"
    oracle.write_bytes(proc.stdout)
    rows = {}
    for line in proc.stdout.decode("ascii").splitlines():
        cols = line.split("\t")
        require(len(cols) == 7 and cols[0] == "Entry", f"bad oracle line: {line}")
        rows[cols[1]] = list(map(int, cols[2:]))
    require(list(rows.keys()) == ORACLE_METHODS, f"unexpected oracle methods: {list(rows.keys())}")
    return dll, oracle, rows


def check_baseline(baseline_hosts, fx, out, caller, oracle):
    raw = out / "baseline.raw.tsv"
    man = out / "baseline.managed.tsv"
    proc = subprocess.run([baseline_hosts / "bcl_audit_host.exe", *args(fx), caller, oracle, raw, man],
                          capture_output=True, timeout=180)
    legacy_math = 0
    legacy_native_divrem = 0
    for line in raw.read_text(encoding="utf-8").splitlines():
        cols = line.split("\t")
        if len(cols) >= 4:
            if cols[2] == "100E5" and (cols[3].startswith("000028") or cols[3] == "0000290A" or cols[3] in ("00001A0C", "00001A0D")):
                legacy_math += 1
            elif cols[2] == "10096":
                legacy_native_divrem += 1
    core_migrated = 0
    for line in man.read_text(encoding="utf-8").splitlines():
        cols = line.split("\t")
        if len(cols) >= 8 and cols[6] in ((MIGRATED_IL_TOKENS | MIGRATED_IC_TOKENS) - {"0600063E", "06000699"}):
            core_migrated += 1
    require(legacy_math > 0 and legacy_native_divrem > 0 and core_migrated == 0,
            f"baseline check unexpected: rc={proc.returncode} legacy_math={legacy_math} "
            f"legacy_native_divrem={legacy_native_divrem} core_migrated={core_migrated}")
    print(f"PASS baseline frozenNY20 reproduced: rc={proc.returncode}, legacy_100E5={legacy_math}, "
          f"legacy_10096={legacy_native_divrem}, core_migrated_frames=0")


def validate_traces(raw_path, man_path, caller_hash):
    raw_lines = [line.split("\t") for line in raw_path.read_text(encoding="utf-8").splitlines()]
    man_lines = [line.split("\t") for line in man_path.read_text(encoding="utf-8").splitlines()]

    # 0 legacy 100E5 (MathScalar) and 0 legacy 10096 (NativeDivRem) in raw.tsv!
    legacy_bad = [r for r in raw_lines if len(r) >= 4 and (
        (r[2] == "100E5" and (r[3].startswith("000028") or r[3] == "0000290A" or r[3] in ("00001A0C", "00001A0D"))) or
        r[2] == "10096"
    )]
    require(not legacy_bad, f"legacy native dispatch survived: {legacy_bad[:5]}")

    # Parse all managed events structurally via linked_events.parse_events
    roots = list(parse_events(man_lines))
    require(all(row[5] == CORE and row[1] in (caller_hash, CORE) for row in man_lines),
            "unexpected caller or target image digest")
    require(len(roots) > 0, "empty managed trace")

    # Negative tamper control: truncating the last line of an enter/return trace MUST fail parse_events
    tampered = man_lines[:-1]
    tamper_failed = False
    try:
        list(parse_events(tampered))
    except ValueError:
        tamper_failed = True
    require(tamper_failed, "negative truncated trace control failed to reject")

    enters = Counter()
    services = Counter()
    throws = Counter()
    legacy8 = Counter()
    for item in roots:
        if isinstance(item, LinkedFrame):
            for ev in item.events():
                if ev.event == "enter":
                    enters[(ev.row[6], ev.row[7])] += 1
                elif ev.event == "service":
                    services[(ev.row[6], ev.row[7])] += 1
                elif ev.event == "throw":
                    throws[(ev.row[6], ev.row[7])] += 1
        else:
            legacy8[(item[6], item[7])] += 1

    entered_tokens = {tok for tok, _ in enters}
    service_tokens = {tok for tok, _ in services}
    legacy8_tokens = {tok for tok, _ in legacy8}
    missing_il = MIGRATED_IL_TOKENS - entered_tokens
    require(not missing_il, f"missing CoreLib IL tokens in managed.tsv: {sorted(missing_il)}")
    missing_ic_svc = MIGRATED_IC_TOKENS - service_tokens
    require(not missing_ic_svc, f"missing CoreLib FMA service calls from Double/Single.FMA: {sorted(missing_ic_svc)}")
    missing_ic_dir = MIGRATED_IC_TOKENS - legacy8_tokens
    require(not missing_ic_dir, f"missing direct CoreLib Math/MathF.FMA audit rows: {sorted(missing_ic_dir)}")

    # Verify Bmi2+X64 capability probe service and CoreLib physical DivRem throws!
    require(any("Bmi2+X64::get_IsSupported" in nm for _, nm in services), "missing Bmi2+X64::get_IsSupported service")
    require(any(tok in ("06000645", "06000646", "06000647", "0600064B") for tok, _ in throws),
            "missing physical CoreLib DivRem throw events")
    require(any("ThrowMinMaxException" in nm for _, nm in throws), "missing CoreLib ThrowMinMaxException throw")
    require(any("ThrowNegateTwosCompOverflow" in nm for _, nm in throws), "missing CoreLib ThrowNegateTwosCompOverflow throw")

    # Verify raw.tsv records 20000/20001 for all 27 migrated targets
    raw_20000 = {r[3] for r in raw_lines if len(r) >= 4 and r[2] in ("20000", "20001")}
    expected_roots = (MIGRATED_IL_TOKENS - {"06002A7F", "06000699"}) | MIGRATED_IC_TOKENS
    missing_raw = expected_roots - raw_20000
    require(not missing_raw, f"missing 20000 raw trace tokens: {sorted(missing_raw)}")

    return {
        "roots": len(roots),
        "enters": sum(enters.values()),
        "distinct_il": len(enters),
        "services": sum(services.values()),
        "throws": sum(throws.values()),
        "ic_direct": sum(legacy8.values()),
    }


def pe_rva_to_off(buf, rva):
    pe = struct.unpack_from("<I", buf, 0x3C)[0]
    nsect = struct.unpack_from("<H", buf, pe + 6)[0]
    opt_sz = struct.unpack_from("<H", buf, pe + 20)[0]
    st = pe + 24 + opt_sz
    for i in range(nsect):
        vsz, vrva, rsz, rptr = struct.unpack_from("<IIII", buf, st + i * 40 + 8)
        if vrva <= rva < vrva + max(vsz, rsz):
            return rptr + (rva - vrva)
    raise ValueError(f"bad rva {hex(rva)}")


def locate_method_il(buf, mrid):
    pe = struct.unpack_from("<I", buf, 0x3C)[0]
    opt = pe + 24
    dd = opt + (112 if struct.unpack_from("<H", buf, opt)[0] == 0x20B else 96)
    cli_off = pe_rva_to_off(buf, struct.unpack_from("<I", buf, dd + 14 * 8)[0])
    md_off = pe_rva_to_off(buf, struct.unpack_from("<I", buf, cli_off + 8)[0])
    pos = md_off + 16 + struct.unpack_from("<I", buf, md_off + 12)[0] + 2
    nstreams = struct.unpack_from("<H", buf, pos)[0]; pos += 2
    t_off = None
    for _ in range(nstreams):
        soff, _ = struct.unpack_from("<II", buf, pos); pos += 8
        end = buf.index(0, pos)
        name = bytes(buf[pos:end]).decode()
        pos = (end + 4) & ~3
        if name == "#~":
            t_off = md_off + soff
    hs = buf[t_off + 6]
    valid = struct.unpack_from("<Q", buf, t_off + 8)[0]
    pos = t_off + 24
    cnt = [0] * 64
    for i in range(64):
        if (valid >> i) & 1:
            cnt[i] = struct.unpack_from("<I", buf, pos)[0]; pos += 4
    ss = 4 if (hs & 1) else 2
    gs = 4 if (hs & 2) else 2
    bs = 4 if (hs & 4) else 2
    ix = lambda t: 4 if cnt[t] >= 65536 else 2
    cs = lambda ts, b: 4 if max(cnt[t] for t in ts) >= (1 << (16 - b)) else 2
    rs = {
        0: 2 + ss + 3 * gs,
        1: cs([0, 0x1A, 0x23, 1], 2) + 2 * ss,
        2: 4 + 2 * ss + cs([2, 1, 0x1B], 2) + ix(4) + ix(6),
        4: 2 + ss + bs,
        6: 4 + 2 + 2 + ss + bs + ix(8),
    }
    tp = {}
    for t in range(7):
        if cnt[t]:
            tp[t] = pos
            pos += cnt[t] * rs[t]
    mo = tp[6] + (mrid - 1) * rs[6]
    rva = struct.unpack_from("<I", buf, mo)[0]
    il_off = 0
    if rva:
        io = pe_rva_to_off(buf, rva)
        il_off = io + (1 if (buf[io] & 3) == 2 else (buf[io + 1] >> 4) * 4)
    return mo, il_off


def make_tampered(out, rt_path, core_path):
    tdir = out / "tampered"
    tdir.mkdir(parents=True, exist_ok=True)
    res = {}

    # 1. Tampered System.Runtime MajorVersion
    rb = bytearray(rt_path.read_bytes())
    pe = struct.unpack_from("<I", rb, 0x3C)[0]
    opt = pe + 24
    dd = opt + (112 if struct.unpack_from("<H", rb, opt)[0] == 0x20B else 96)
    cli_off = pe_rva_to_off(rb, struct.unpack_from("<I", rb, dd + 14 * 8)[0])
    md_off = pe_rva_to_off(rb, struct.unpack_from("<I", rb, cli_off + 8)[0])
    pos = md_off + 16 + struct.unpack_from("<I", rb, md_off + 12)[0] + 2
    nstreams = struct.unpack_from("<H", rb, pos)[0]; pos += 2
    streams = {}
    for _ in range(nstreams):
        soff, ssz = struct.unpack_from("<II", rb, pos); pos += 8
        end = rb.index(0, pos)
        streams[bytes(rb[pos:end]).decode()] = (md_off + soff, ssz)
        pos = (end + 4) & ~3
    # Find Assembly table (table 32) in #~
    to = streams["#~"][0]
    hs = rb[to + 6]; val = struct.unpack_from("<Q", rb, to + 8)[0]
    p2 = to + 24; cnt = [0] * 64
    for i in range(64):
        if (val >> i) & 1: cnt[i] = struct.unpack_from("<I", rb, p2)[0]; p2 += 4
    ss = 4 if (hs & 1) else 2; gs = 4 if (hs & 2) else 2; bs = 4 if (hs & 4) else 2
    ix = lambda t: 4 if cnt[t] >= 65536 else 2
    cs = lambda ts, b: 4 if max(cnt[t] for t in ts) >= (1 << (16 - b)) else 2
    rs_all = {
        0: 2+ss+3*gs, 1: cs([0,0x1a,0x23,1],2)+2*ss, 2: 4+2*ss+cs([2,1,0x1b],2)+ix(4)+ix(6),
        4: 2+ss+bs, 6: 4+2+2+ss+bs+ix(8), 8: 2+2+ss, 9: ix(2)+cs([2,1,0x1b],2),
        10: cs([2,1,0x1a,6,0x1b],3)+ss+bs, 11: 2+cs([4,8,0x17],2)+bs,
        12: cs([6,4,1,2,8,9,10,0,0xe,0x17,0x14,0x11,0x1a,0x1b,0x20,0x23,0x26,0x27,0x2a,0x2c,0x2b],5)+cs([6,10],3)+bs,
        13: cs([4,8],1)+bs, 14: 2+cs([2,6,0x20],2)+bs, 15: 2+4+ix(2), 16: 4+ix(4), 17: bs,
        18: ix(2)+ix(0x14), 20: 2+ss+cs([2,1,0x1b],2), 21: ix(2)+ix(0x17), 23: 2+ss+bs,
        24: 2+ix(6)+cs([0x14,0x17],1), 25: ix(2)+2*cs([6,10],1), 26: ss, 27: bs,
        28: 2+cs([4,6],1)+ss+ix(26), 29: 4+ix(4), 32: 4+8+4+bs+2*ss, 35: 8+4+bs+2*ss+bs,
    }
    asm_off = None
    for t in range(33):
        if cnt[t]:
            if t == 32: asm_off = p2
            p2 += cnt[t] * rs_all[t]
    rb_ver = bytearray(rb)
    struct.pack_into("<H", rb_ver, asm_off + 4, 11) # MajorVersion 10 -> 11
    p_ver = tdir / "System.Runtime.ver.dll"
    p_ver.write_bytes(rb_ver)
    res["tampered_rt_version"] = p_ver

    # 2. Tampered System.Runtime ExportedType "Math\0" -> "MatX\0"
    rb_exp = bytearray(rb)
    str_off, str_sz = streams["#Strings"]
    needle = b"\x00Math\x00"
    idx = rb_exp.find(needle, str_off, str_off + str_sz)
    require(idx != -1, "could not locate Math string in System.Runtime")
    rb_exp[idx + 4] = ord("X")
    p_exp = tdir / "System.Runtime.exp.dll"
    p_exp.write_bytes(rb_exp)
    res["tampered_rt_export"] = p_exp

    # 3. CoreLib IL tamper: invalid opcode in Math.DivRem(int, int, out int) (06000645)
    cb = core_path.read_bytes()
    cb1 = bytearray(cb)
    _, il_divrem = locate_method_il(cb1, 0x0645)
    cb1[il_divrem + 2] = 0xFF # corrupt div opcode
    p_div = tdir / "CoreLib.divrem_op.dll"
    p_div.write_bytes(cb1)
    res["tampered_core_divrem_op"] = p_div

    # 4. CoreLib branch tamper: bad brfalse.s offset in Math.BigMul(long, long, out long) (0600063F)
    cb2 = bytearray(cb)
    _, il_bigmul = locate_method_il(cb2, 0x063F)
    require(cb2[il_bigmul + 1] == 0x2C, "expected brfalse.s at IL_0001 in 0600063F")
    cb2[il_bigmul + 2] = 0x70 # out-of-bounds target
    p_bm = tdir / "CoreLib.bigmul_br.dll"
    p_bm.write_bytes(cb2)
    res["tampered_core_bigmul_br"] = p_bm

    # 5. CoreLib InternalCall tamper: clear impl_flags 0x1000 on Math.FusedMultiplyAdd (06000623)
    cb3 = bytearray(cb)
    mo_fma, _ = locate_method_il(cb3, 0x0623)
    require(struct.unpack_from("<H", cb3, mo_fma + 4)[0] == 0x1000, "expected IC impl_flags on 06000623")
    struct.pack_into("<H", cb3, mo_fma + 4, 0x0000)
    p_fma = tdir / "CoreLib.fma_ic.dll"
    p_fma.write_bytes(cb3)
    res["tampered_core_fma_ic"] = p_fma

    # 6. CoreLib ValueTuple`2..ctor tamper (06002A7F): corrupt stfld opcode
    cb4 = bytearray(cb)
    _, il_vt2 = locate_method_il(cb4, 0x2A7F)
    require(cb4[il_vt2 + 2] == 0x7D, "expected stfld at IL_0002 in 06002A7F")
    cb4[il_vt2 + 2] = 0xFF
    p_vt2 = tdir / "CoreLib.vt2_op.dll"
    p_vt2.write_bytes(cb4)
    res["tampered_core_vt2_op"] = p_vt2

    return res


def check_refusals(hosts, fx, out, caller, rows):
    rt, core = fx
    tampered = make_tampered(out, rt, core)
    # Test the 5 newly migrated methods across every negative dependency configuration
    subset = out / "refusal_cases.tsv"
    migrated_methods = ["DivRemOutCore", "DivRemTupleMath", "DivRemTuplePrimitives", "BigMulSignedOut", "FmaCore"]
    subset.write_text("".join(f"Entry\t{m}\t" + "\t".join(map(str, rows[m])) + "\n" for m in migrated_methods),
                      encoding="ascii")
    matrix = [
        ("missing_corelib", [rt]),
        ("missing_runtime", [core]),
        ("dup_corelib", [rt, core, core]),
        ("dup_runtime", [rt, rt, core]),
        ("tampered_rt_version", [tampered["tampered_rt_version"], core]),
        ("tampered_rt_export", [tampered["tampered_rt_export"], core]),
        ("tampered_core_divrem_op", [rt, tampered["tampered_core_divrem_op"]]),
        ("tampered_core_bigmul_br", [rt, tampered["tampered_core_bigmul_br"]]),
        ("tampered_core_fma_ic", [rt, tampered["tampered_core_fma_ic"]]),
        ("tampered_core_vt2_op", [rt, tampered["tampered_core_vt2_op"]]),
    ]
    for name, images in matrix:
        rc, log, raw, man = run_dual(hosts, out, f"refuse_{name}", images, caller, subset)
        require(rc != 0, f"refusal {name} unexpectedly succeeded")
        statuses = set(re.findall(r"status=(\d+)", log))
        require(statuses and statuses.issubset({"3", "4", "5"}), f"refusal {name} unexpected statuses={statuses}")
        require("PASS Entry::" not in log, f"refusal {name} leaked a passing method")
        if name == "tampered_core_fma_ic":
            # Removing InternalCall from an RVA-less method makes the PE invalid.
            # consumer.c opens both trace files only after every load succeeds.
            require(statuses == {"3"} and "load failed status=3 handle=ffffffffffffffff" in log and
                    "MethodDef RVA inconsistent with method flags" in log,
                    f"refusal {name} did not fail at PE validation")
            require(not raw.exists() and not man.exists(), f"refusal {name} opened trace files")
            continue
        man_lines = [l for l in man.read_text(encoding="utf-8").splitlines() if l.strip()]
        require(not man_lines, f"refusal {name} emitted {len(man_lines)} managed events")
    print(f"PASS refusal+PE-tamper matrix: {len(matrix)}/{len(matrix)} cases cleanly refused dual-host with 0 managed events")


def check_bare_and_linked_priority(hosts, fx, out):
    # Compile standalone priority Math21 (DivRem/BigMul/FMA subset) & NativeMore (IntPtr/UIntPtr.DivRem)
    # and run BOTH bare (standalone compatibility) AND linked (CoreLib IL)!
    src = r'''using System;
public static class Entry {
    public static int DivSbyte(int x) { var r = Math.DivRem((sbyte)x, (sbyte)(x < 0 ? -7 : 3)); return (int)r.Quotient * 31 + (int)r.Remainder; }
    public static int DivByte(int x) { var r = Math.DivRem((byte)x, (byte)7); return (int)r.Quotient * 31 + (int)r.Remainder; }
    public static int DivShort(int x) { var r = Math.DivRem((short)x, (short)(x < 0 ? -7 : 3)); return (int)r.Quotient * 31 + (int)r.Remainder; }
    public static int DivUshort(int x) { var r = Math.DivRem((ushort)x, (ushort)7); return (int)r.Quotient * 31 + (int)r.Remainder; }
    public static int DivInt(int x) { var r = Math.DivRem(x, x < 0 ? -7 : 3); return r.Quotient * 31 + r.Remainder; }
    public static int DivUint(int x) { var r = Math.DivRem((uint)x, 7u); return unchecked((int)(r.Quotient * 31u + r.Remainder)); }
    public static int DivLong(int x) { var r = Math.DivRem((long)x * 123456789L, x < 0 ? -7L : 3L); return unchecked((int)r.Quotient * 31 + (int)r.Remainder); }
    public static int DivUlong(int x) { var r = Math.DivRem(unchecked((ulong)(long)x) * 123456789UL, 7UL); return unchecked((int)r.Quotient * 31 + (int)r.Remainder); }
    public static int DivNint(int x) { var r = Math.DivRem((nint)x, (nint)(x < 0 ? -7 : 3)); return unchecked((int)r.Quotient * 31 + (int)r.Remainder); }
    public static int DivNuint(int x) { var r = Math.DivRem(unchecked((nuint)(nint)x), (nuint)7); return unchecked((int)r.Quotient * 31 + (int)r.Remainder); }
    public static int DivOut(int x) { int q = Math.DivRem(x, -7, out int r); long u = Math.DivRem((long)x * 1000000001L, 987654321L, out long v); return unchecked(((q * 31 + r) * 31 + (int)u) * 31 + (int)v); }
    public static int PrimDivRem(int x) {
        var a = sbyte.DivRem((sbyte)x, (sbyte)7);
        var b = int.DivRem(x, -7);
        var c = nint.DivRem((nint)x, (nint)5);
        var d = nuint.DivRem(unchecked((nuint)(nint)x), (nuint)17);
        return unchecked((a.Quotient ^ a.Remainder) + (b.Quotient ^ b.Remainder) + (int)(c.Quotient ^ c.Remainder) + (int)(d.Quotient ^ d.Remainder));
    }
    public static int SignedBigMulOut(int x) {
        long a = (long)x * 4294967296L + 17;
        long b = (long)x * -2147483649L - 31;
        long hi = Math.BigMul(a, b, out long lo);
        return unchecked(((int)hi * 31 + (int)(hi >> 32)) * 31 + (int)lo + (int)(lo >> 32));
    }
    public static int FmaBoth(int x) {
        double a = (x & 15) * 0.25 - 1.5;
        float b = (float)a;
        int h = (int)(Math.FusedMultiplyAdd(a, -1.25, 0.5) * 1000.0);
        h = unchecked(h * 31 + (int)(MathF.FusedMultiplyAdd(b, -1.25f, 0.5f) * 1000.0f));
        h = unchecked(h * 31 + (int)(double.FusedMultiplyAdd(a, 1.75, -0.25) * 1000.0));
        return unchecked(h * 31 + (int)(float.FusedMultiplyAdd(b, 1.75f, -0.25f) * 1000.0f));
    }
    public static void Main() {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        void Row(string n, Converter<int, int> f) => Console.WriteLine("Entry\t" + n + "\t" + string.Join("\t", Array.ConvertAll(inputs, f)));
        Row(nameof(DivSbyte), DivSbyte); Row(nameof(DivByte), DivByte); Row(nameof(DivShort), DivShort);
        Row(nameof(DivUshort), DivUshort); Row(nameof(DivInt), DivInt); Row(nameof(DivUint), DivUint);
        Row(nameof(DivLong), DivLong); Row(nameof(DivUlong), DivUlong); Row(nameof(DivNint), DivNint);
        Row(nameof(DivNuint), DivNuint); Row(nameof(DivOut), DivOut); Row(nameof(PrimDivRem), PrimDivRem);
        Row(nameof(SignedBigMulOut), SignedBigMulOut); Row(nameof(FmaBoth), FmaBoth);
    }
}
'''
    dll = build(out / "standalone", "MathStandalone", src, "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                          capture_output=True, timeout=90, check=True)
    tsv = out / "standalone.oracle.tsv"
    tsv.write_bytes(proc.stdout)
    rc_bare, _, _, man_bare = run_dual(hosts, out, "standalone_bare", [], dll, tsv)
    require(rc_bare == 0, "bare standalone Math regression failed")
    require(not man_bare.read_text(encoding="utf-8").strip(), "bare standalone unexpectedly emitted managed events")
    rc_link, _, raw_link, man_link = run_dual(hosts, out, "standalone_linked", fx, dll, tsv)
    require(rc_link == 0, "linked standalone Math regression failed")
    man_events = [l for l in man_link.read_text(encoding="utf-8").splitlines() if l.strip()]
    require(len(man_events) > 0, "linked standalone emitted 0 managed events")
    legacy_bad = [l for l in raw_link.read_text(encoding="utf-8").splitlines()
                  if "\t100E5\t000028" in l or "\t100E5\t0000290A" in l or "\t100E5\t00001A0" in l or "\t10096\t" in l]
    require(not legacy_bad, f"linked standalone hit legacy native: {legacy_bad[:3]}")
    print(f"PASS bare+linked standalone regression dual-host: bare 70/70 (0 managed) + linked 70/70 ({len(man_events)} CoreLib events, 0 legacy)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--recovery", type=Path)
    opts = parser.parse_args()

    out = opts.out.resolve()
    out.mkdir(parents=True)
    fx = framework(opts.runtime.resolve())
    caller, oracle, rows = build_caller(out)
    caller_hash = digest(caller)

    if opts.baseline:
        check_baseline(opts.baseline.resolve(), fx, out, caller, oracle)

    # Forward & Reverse dual-host verification
    rc_fwd, _, raw_fwd, man_fwd = run_dual(opts.hosts.resolve(), out, "forward", fx, caller, oracle)
    require(rc_fwd == 0, "forward dual-host failed")
    stats_fwd = validate_traces(raw_fwd, man_fwd, caller_hash)

    rc_rev, _, raw_rev, man_rev = run_dual(opts.hosts.resolve(), out, "reverse", list(reversed(fx)), caller, oracle)
    require(rc_rev == 0, "reverse dual-host failed")
    stats_rev = validate_traces(raw_rev, man_rev, caller_hash)
    require(stats_fwd == stats_rev, f"forward vs reverse trace stats mismatch: {stats_fwd} != {stats_rev}")
    print(f"PASS Math helpers forward+reverse dual-host: 45/45 rows, 27/27 migrated overloads, "
          f"{stats_fwd['roots']} roots, {stats_fwd['distinct_il']} distinct CoreLib IL methods "
          f"({stats_fwd['enters']} enters, {stats_fwd['services']} services, {stats_fwd['throws']} throws, "
          f"{stats_fwd['ic_direct']} direct IC audits, 0 legacy)")

    check_refusals(opts.hosts.resolve(), fx, out, caller, rows)

    if opts.recovery:
        proc = subprocess.run([opts.recovery.resolve(), fx[0], fx[1], caller],
                              capture_output=True, text=True, timeout=60)
        if proc.stdout:
            print(proc.stdout.strip())
        if proc.stderr:
            print(proc.stderr.strip(), file=sys.stderr)
        require(proc.returncode == 0 and "PASS math_helpers_recovery" in proc.stdout,
                f"C ABI recovery failed rc={proc.returncode}")

    check_bare_and_linked_priority(opts.hosts.resolve(), fx, out)


if __name__ == "__main__":
    main()
