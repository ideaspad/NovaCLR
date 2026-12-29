"""TASK-034 / TASK-054: Differential & CoreLib IL audit for System.Int128 and System.UInt128.

Requires Python 3.11+, SDK 10.0.403, .NET 10.0.14 x64 and matching plain/audit hosts.
python -B tests/compat/bcl_audit/wide_integer_ops.py --hosts HOSTS --runtime FX --out NEW
"""
import argparse
import collections
import hashlib
from pathlib import Path
import struct
import subprocess

IMAGES = {
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
}
CORE_SHA = IMAGES["System.Private.CoreLib.dll"]

METHODS = (
    "SignedCtorAndConstants",
    "UnsignedCtorAndConstants",
    "SignedArithmetic",
    "UnsignedArithmetic",
    "SignedDivRemAndBigMul",
    "UnsignedDivRemAndBigMul",
    "SignedCheckedAndErrors",
    "UnsignedCheckedAndErrors",
    "SignedBitwiseAndShifts",
    "UnsignedBitwiseAndShifts",
    "SignedBitCountsAndMath",
    "UnsignedBitCountsAndMath",
    "SignedComparisonsAndBoxed",
    "UnsignedComparisonsAndBoxed",
    "IntegerAndCrossConversions",
    "FloatingConversions",
    "SharedHashSeed",
    "RecoveryControl",
)

REQUIRED_CALLEES = (
    ("enter", "System.Int128::.ctor"),
    ("enter", "System.UInt128::.ctor"),
    ("enter", "System.Int128::get_Zero"),
    ("enter", "System.Int128::get_One"),
    ("enter", "System.Int128::get_NegativeOne"),
    ("enter", "System.Int128::get_MinValue"),
    ("enter", "System.Int128::get_MaxValue"),
    ("enter", "System.UInt128::get_Zero"),
    ("enter", "System.UInt128::get_One"),
    ("enter", "System.UInt128::get_MinValue"),
    ("enter", "System.UInt128::get_MaxValue"),
    ("enter", "System.Int128::op_Addition"),
    ("enter", "System.Int128::op_CheckedAddition"),
    ("enter", "System.Int128::op_Subtraction"),
    ("enter", "System.Int128::op_CheckedSubtraction"),
    ("enter", "System.Int128::op_Multiply"),
    ("enter", "System.Int128::op_CheckedMultiply"),
    ("enter", "System.Int128::op_Division"),
    ("enter", "System.Int128::op_CheckedDivision"),
    ("enter", "System.Int128::op_Modulus"),
    ("enter", "System.Int128::DivRem"),
    ("enter", "System.Int128::BigMul"),
    ("enter", "System.UInt128::op_Addition"),
    ("enter", "System.UInt128::op_CheckedAddition"),
    ("enter", "System.UInt128::op_Subtraction"),
    ("enter", "System.UInt128::op_CheckedSubtraction"),
    ("enter", "System.UInt128::op_Multiply"),
    ("enter", "System.UInt128::op_CheckedMultiply"),
    ("enter", "System.UInt128::op_Division"),
    ("enter", "System.UInt128::op_CheckedDivision"),
    ("enter", "System.UInt128::op_Modulus"),
    ("enter", "System.UInt128::DivRem"),
    ("enter", "System.UInt128::BigMul"),
    ("enter", "System.Math::BigMul"),
    ("enter", "System.ValueTuple`2::.ctor"),
    ("enter", "System.UInt128::<op_Division>g__DivideSlow|110_2"),
    ("enter", "System.Span`1::.ctor"),
    ("enter", "System.Span`1::get_Item"),
    ("enter", "System.Span`1::Clear"),
    ("enter", "System.Span`1::Slice"),
    ("enter", "System.Span`1::op_Implicit"),
    ("enter", "System.ReadOnlySpan`1::.ctor"),
    ("enter", "System.ReadOnlySpan`1::get_Item"),
    ("enter", "System.Int128::GetHashCode"),
    ("enter", "System.UInt128::GetHashCode"),
    ("enter", "System.HashCode::Combine"),
    ("enter", "System.HashCode::.cctor"),
    ("enter", "System.HashCode::GenerateGlobalSeed"),
    ("enter", "System.HashCode::MixEmptyState"),
    ("enter", "System.HashCode::QueueRound"),
    ("enter", "System.HashCode::MixFinal"),
    ("enter", "System.UInt64::GetHashCode"),
    ("service", "Interop::GetRandomBytes"),
    ("enter", "System.Int128::Equals"),
    ("enter", "System.Int128::CompareTo"),
    ("enter", "System.UInt128::Equals"),
    ("enter", "System.UInt128::CompareTo"),
    ("enter", "System.Int128::Clamp"),
    ("enter", "System.UInt128::Clamp"),
    ("enter", "System.Math::ThrowMinMaxException"),
    ("enter", "System.Math::ThrowNegateTwosCompOverflow"),
    ("enter", "System.ThrowHelper::ThrowOverflowException"),
    ("enter", "System.ThrowHelper::ThrowDivideByZeroException"),
    ("enter", "System.ThrowHelper::ThrowValueArgumentOutOfRange_NeedNonNegNumException"),
    ("enter", "System.SR::get_Arg_MustBeInt128"),
    ("enter", "System.SR::get_Arg_MustBeUInt128"),
    ("service", "System.SR::Format"),
    ("enter", "System.Int128::ToInt128"),
    ("enter", "System.UInt128::ToUInt128"),
    ("enter", "System.Int128::op_Implicit"),
    ("enter", "System.Int128::op_Explicit"),
    ("enter", "System.Int128::op_CheckedExplicit"),
    ("enter", "System.UInt128::op_Implicit"),
    ("enter", "System.UInt128::op_Explicit"),
    ("enter", "System.UInt128::op_CheckedExplicit"),
)


def require(cond: bool, msg: str) -> None:
    if not cond:
        raise AssertionError(msg)


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build_caller(out: Path, source: Path) -> tuple[Path, Path, dict[str, str]]:
    proj = out / "caller"
    proj.mkdir(parents=True, exist_ok=True)
    (proj / "WideIntegerOps.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup>'
        "<TargetFramework>net10.0</TargetFramework>"
        "<OutputType>Exe</OutputType>"
        "<LangVersion>14</LangVersion>"
        "<PathMap>$(MSBuildProjectDirectory)=/_</PathMap>"
        "</PropertyGroup></Project>\n",
        encoding="utf-8",
    )
    runner = [
        "public static class Runner {",
        "  public static void Main() {",
        '    if (System.IntPtr.Size != 8 || System.Environment.Version.ToString() != "10.0.14") throw new System.Exception();',
        "    System.Console.Error.WriteLine(typeof(System.Int128).Assembly.Location);",
        "    int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];",
    ]
    for m in METHODS:
        runner.append(
            f'    System.Console.WriteLine("Entry\\t{m}\\t" + string.Join("\\t", System.Array.ConvertAll(xs, Entry.{m})));'
        )
    runner.append("  }\n}")
    (proj / "WideIntegerOps.cs").write_text(
        source.read_text(encoding="utf-8") + "\n" + "\n".join(runner) + "\n",
        encoding="utf-8",
    )
    subprocess.run(
        ["dotnet", "build", "-c", "Release", "-p:NuGetAudit=false", "--nologo", "-v", "q", str(proj / "WideIntegerOps.csproj")],
        check=True, timeout=180,
    )
    dll = proj / "bin/Release/net10.0/WideIntegerOps.dll"
    oracle = subprocess.run(
        ["dotnet", "exec", "--fx-version", "10.0.14", str(dll)],
        capture_output=True, text=True, check=True, timeout=120,
    )
    core_path = Path(oracle.stderr.strip().splitlines()[0])
    require(sha256(core_path) == CORE_SHA, f"oracle CoreLib mismatch: {core_path}")
    tsv = out / "oracle.tsv"
    tsv.write_text(oracle.stdout, encoding="utf-8")
    row_map = {}
    for line in oracle.stdout.splitlines():
        parts = line.split("\t")
        require(len(parts) == 7 and parts[0] == "Entry", f"bad oracle line: {line}")
        row_map[parts[1]] = line
    require(tuple(row_map) == METHODS, "oracle method inventory mismatch")
    require(row_map["SharedHashSeed"].split("\t")[2:] == ["3"] * 5, "oracle hash limb order changed")
    return dll, tsv, row_map


def run_host(exe: Path, deps: list[Path], dll: Path, cases: Path,
             raw: Path | None = None, managed: Path | None = None) -> subprocess.CompletedProcess:
    cmd = [str(exe)]
    for d in deps:
        cmd += ["--load", str(d)]
    cmd += [str(dll), str(cases)]
    if raw is not None and managed is not None:
        cmd += [str(raw), str(managed)]
    return subprocess.run(cmd, capture_output=True, text=True, timeout=600)


def run_dual(hosts: Path, deps: list[Path], dll: Path, cases: Path, out: Path, label: str):
    plain = run_host(hosts / "priority_plain.exe", deps, dll, cases)
    raw = out / f"{label}.raw.tsv"
    managed = out / f"{label}.managed.tsv"
    audit = run_host(hosts / "bcl_audit_host.exe", deps, dll, cases, raw, managed)
    (out / f"{label}.plain.stdout.txt").write_text(plain.stdout, encoding="utf-8")
    (out / f"{label}.plain.stderr.txt").write_text(plain.stderr, encoding="utf-8")
    (out / f"{label}.audit.stdout.txt").write_text(audit.stdout, encoding="utf-8")
    (out / f"{label}.audit.stderr.txt").write_text(audit.stderr, encoding="utf-8")
    require(plain.returncode == audit.returncode, f"{label}: host rc mismatch {plain.returncode} vs {audit.returncode}")
    require(plain.stdout == audit.stdout, f"{label}: host stdout mismatch")
    require(plain.stderr == audit.stderr, f"{label}: host stderr mismatch")
    raw_lines = [l.split("\t") for l in raw.read_text(encoding="utf-8").splitlines() if l.strip()] if raw.exists() else []
    mng_lines = [l.split("\t") for l in managed.read_text(encoding="utf-8").splitlines() if l.strip()] if managed.exists() else []
    return plain, raw_lines, mng_lines


def parse_pe_tables(data: bytes):
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    opt_start = pe + 24
    opt_sz = struct.unpack_from("<H", data, pe + 20)[0]
    sec_start = opt_start + opt_sz
    secs = [struct.unpack_from("<IIII", data, sec_start + i * 40 + 8) for i in range(nsec)]

    def rva2off(rva: int) -> int:
        for vsz, va, rsz, ra in secs:
            if va <= rva < va + max(vsz, rsz):
                return ra + (rva - va)
        raise ValueError(f"bad rva {rva:#x}")

    magic = struct.unpack_from("<H", data, opt_start)[0]
    dd = opt_start + (112 if magic == 0x20B else 96)
    cli = rva2off(struct.unpack_from("<I", data, dd + 14 * 8)[0])
    md = rva2off(struct.unpack_from("<I", data, cli + 8)[0])
    vl = struct.unpack_from("<I", data, md + 12)[0]
    sc = struct.unpack_from("<H", data, md + 16 + vl + 2)[0]
    p = md + 16 + vl + 4
    streams = {}
    for _ in range(sc):
        so, ss = struct.unpack_from("<II", data, p)
        p += 8
        e = data.index(b"\x00", p)
        nm = data[p:e].decode("ascii")
        p = (e + 4) & ~3
        streams[nm] = (md + so, ss)
    t_off, _ = streams["#~"]
    s_off, _ = streams["#Strings"]
    b_off, _ = streams["#Blob"]
    hs = data[t_off + 6]
    valid = struct.unpack_from("<Q", data, t_off + 8)[0]
    p = t_off + 24
    counts = {}
    for i in range(64):
        if (valid >> i) & 1:
            counts[i] = struct.unpack_from("<I", data, p)[0]
            p += 4
    ssz = 4 if hs & 1 else 2
    gsz = 4 if hs & 2 else 2
    bsz = 4 if hs & 4 else 2

    def tidx(t: int) -> int:
        return 4 if counts.get(t, 0) >= 65536 else 2

    def cidx(ts: list[int], bits: int) -> int:
        return 4 if max((counts.get(t, 0) for t in ts), default=0) >= (1 << (16 - bits)) else 2

    rsz = {
        0: 2 + ssz + 3 * gsz,
        1: cidx([0, 1, 26, 35], 2) + 2 * ssz,
        2: 4 + 2 * ssz + cidx([2, 1, 27], 2) + tidx(4) + tidx(6),
        4: 2 + ssz + bsz,
        6: 4 + 2 + 2 + ssz + bsz + tidx(8),
        8: 2 + 2 + ssz,
        9: tidx(2) + cidx([2, 1, 27], 2),
        10: cidx([2, 1, 26, 6, 27], 3) + ssz + bsz,
    }
    offs = {}
    for t in range(11):
        if t in counts:
            offs[t] = p
            p += counts[t] * rsz[t]

    def gs(off: int) -> str:
        return data[s_off + off : data.index(b"\x00", s_off + off)].decode("utf-8")

    return {
        "rva2off": rva2off, "counts": counts, "offs": offs, "rsz": rsz,
        "ssz": ssz, "bsz": bsz, "tidx": tidx, "cidx": cidx, "gs": gs,
        "b_off": b_off,
    }


def check_positive(hosts: Path, deps: list[Path], dll: Path, tsv: Path, out: Path, label: str):
    res, raw_lines, mng_lines = run_dual(hosts, deps, dll, tsv, out, label)
    require(res.returncode == 0, f"{label}: failed rc={res.returncode}\n{res.stderr}")
    for m in METHODS:
        require(f"PASS Entry::{m} 5" in res.stdout, f"{label}: missing PASS for {m}")
    op_counts = collections.Counter(r[2] for r in raw_lines)
    require(op_counts.get("100C7", 0) == 0, f"{label}: unexpected legacy 100C7 hits: {op_counts}")
    require(op_counts.get("1011A", 0) == 0, f"{label}: unexpected legacy 1011A hits: {op_counts}")
    require(op_counts.get("20000", 0) > 2000, f"{label}: too few 20000 hits: {op_counts}")
    require(op_counts.get("20001", 0) > 50, f"{label}: too few 20001 unwind hits: {op_counts}")
    require(all(len(r) == 9 for r in mng_lines), f"{label}: malformed managed trace row")
    callees = collections.Counter((r[8], r[7]) for r in mng_lines if len(r) >= 9)
    missing = [pair for pair in REQUIRED_CALLEES if callees[pair] == 0]
    require(not missing, f"{label}: missing required CoreLib IL callees: {missing}")
    for r in mng_lines:
        if len(r) >= 9:
            require(r[5] == CORE_SHA, f"{label}: unexpected target image digest in {r}")
    print(f"PASS {label}: {len(METHODS)}/{len(METHODS)} methods ({len(METHODS)*5} rows), ops={dict(op_counts)}, managed_events={len(mng_lines)}, unique_callees={len({k[1] for k in callees})}", flush=True)
    return op_counts, callees


def build_tampers(core_path: Path, caller_path: Path, out: Path):
    core_bytes = core_path.read_bytes()
    info = parse_pe_tables(core_bytes)
    offs, rsz, counts = info["offs"], info["rsz"], info["counts"]
    ssz, tidx, gs, rva2off = info["ssz"], info["tidx"], info["gs"], info["rva2off"]

    def find_type(ns: str, name: str) -> int:
        for r in range(1, counts[2] + 1):
            o = offs[2] + (r - 1) * rsz[2]
            nm = gs(struct.unpack_from("<I" if ssz == 4 else "<H", core_bytes, o + 4)[0])
            n = gs(struct.unpack_from("<I" if ssz == 4 else "<H", core_bytes, o + 4 + ssz)[0])
            if n == ns and nm == name:
                return r
        raise AssertionError(f"type not found: {ns}.{name}")

    def type_ranges(trid: int):
        o = offs[2] + (trid - 1) * rsz[2]
        fl = struct.unpack_from("<I" if tidx(4) == 4 else "<H", core_bytes, o + rsz[2] - tidx(4) - tidx(6))[0]
        ml = struct.unpack_from("<I" if tidx(6) == 4 else "<H", core_bytes, o + rsz[2] - tidx(6))[0]
        if trid == counts[2]:
            fe, me = counts[4] + 1, counts[6] + 1
        else:
            o2 = offs[2] + trid * rsz[2]
            fe = struct.unpack_from("<I" if tidx(4) == 4 else "<H", core_bytes, o2 + rsz[2] - tidx(4) - tidx(6))[0]
            me = struct.unpack_from("<I" if tidx(6) == 4 else "<H", core_bytes, o2 + rsz[2] - tidx(6))[0]
        return (fl, fe), (ml, me)

    tampers = []

    # 1. Int128::.ctor duplicate _lower store -> status 3
    int128_rid = find_type("System", "Int128")
    (f0, f1), (m0, m1) = type_ranges(int128_rid)
    ctor_il_off = None
    for m in range(m0, m1):
        mo = offs[6] + (m - 1) * rsz[6]
        if gs(struct.unpack_from("<I" if ssz == 4 else "<H", core_bytes, mo + 8)[0]) == ".ctor":
            rva = struct.unpack_from("<I", core_bytes, mo)[0]
            io = rva2off(rva)
            b0 = core_bytes[io]
            ctor_il_off = io + (1 if (b0 & 3) == 2 else 12)
            break
    require(ctor_il_off is not None and core_bytes[ctor_il_off : ctor_il_off + 3] == bytes.fromhex("02047d"), "unexpected Int128..ctor IL")
    dup_ctor = bytearray(core_bytes)
    dup_ctor[ctor_il_off + 10 : ctor_il_off + 14] = core_bytes[ctor_il_off + 3 : ctor_il_off + 7]
    p1 = out / "tamper_ctor_dup.dll"
    p1.write_bytes(dup_ctor)
    tampers.append(("tamper-ctor-dup-field", p1, "SignedCtorAndConstants", 3))

    # 2. Int128::_lower non-initonly flag -> status 5
    lower_off = None
    for f in range(f0, f1):
        fo = offs[4] + (f - 1) * rsz[4]
        if gs(struct.unpack_from("<I" if ssz == 4 else "<H", core_bytes, fo + 2)[0]) == "_lower":
            lower_off = fo
            break
    require(lower_off is not None and struct.unpack_from("<H", core_bytes, lower_off)[0] == 0x0021, "unexpected Int128._lower flags")
    w_lower = bytearray(core_bytes)
    struct.pack_into("<H", w_lower, lower_off, 0x0001)
    p2 = out / "tamper_lower_writable.dll"
    p2.write_bytes(w_lower)
    tampers.append(("tamper-lower-writable", p2, "SignedArithmetic", 5))

    # 3. UInt128::GetHashCode newslot flag (0x01c6 instead of 0x00c6) -> status 5
    u128_rid = find_type("System", "UInt128")
    _, (um0, um1) = type_ranges(u128_rid)
    ghc_off = None
    for m in range(um0, um1):
        mo = offs[6] + (m - 1) * rsz[6]
        if gs(struct.unpack_from("<I" if ssz == 4 else "<H", core_bytes, mo + 8)[0]) == "GetHashCode":
            ghc_off = mo + 6
            break
    require(ghc_off is not None and struct.unpack_from("<H", core_bytes, ghc_off)[0] == 0x00C6, "unexpected UInt128.GetHashCode flags")
    ns_ghc = bytearray(core_bytes)
    struct.pack_into("<H", ns_ghc, ghc_off, 0x01C6)
    p3 = out / "tamper_gethashcode_newslot.dll"
    p3.write_bytes(ns_ghc)
    tampers.append(("tamper-gethashcode-newslot", p3, "UnsignedComparisonsAndBoxed", 5))

    # 4. HashCode::s_seed non-initonly flag (0x0011 instead of 0x0031) -> status 5
    hc_rid = find_type("System", "HashCode")
    (hf0, hf1), _ = type_ranges(hc_rid)
    seed_off = None
    for f in range(hf0, hf1):
        fo = offs[4] + (f - 1) * rsz[4]
        if gs(struct.unpack_from("<I" if ssz == 4 else "<H", core_bytes, fo + 2)[0]) == "s_seed":
            seed_off = fo
            break
    require(seed_off is not None and struct.unpack_from("<H", core_bytes, seed_off)[0] == 0x0031, "unexpected HashCode.s_seed flags")
    w_seed = bytearray(core_bytes)
    struct.pack_into("<H", w_seed, seed_off, 0x0011)
    p4 = out / "tamper_hashseed_writable.dll"
    p4.write_bytes(w_seed)
    tampers.append(("tamper-hashseed-writable", p4, "SignedComparisonsAndBoxed", 5))

    # 5. Tampered caller PE: mutate Int128::op_Addition MemberRef signature
    caller_bytes = caller_path.read_bytes()
    cinfo = parse_pe_tables(caller_bytes)
    coffs, crsz, ccounts = cinfo["offs"], cinfo["rsz"], cinfo["counts"]
    cssz, cbsz, ccidx, cgs, cb_off = cinfo["ssz"], cinfo["bsz"], cinfo["cidx"], cinfo["gs"], cinfo["b_off"]
    cs = ccidx([2, 1, 26, 6, 27], 3)
    mut_caller = bytearray(caller_bytes)
    mutated = False
    for r in range(1, ccounts[10] + 1):
        o = coffs[10] + (r - 1) * crsz[10]
        nm = cgs(struct.unpack_from("<I" if cssz == 4 else "<H", caller_bytes, o + cs)[0])
        if nm == "op_Addition":
            bi = struct.unpack_from("<I" if cbsz == 4 else "<H", caller_bytes, o + cs + cssz)[0]
            blen = caller_bytes[cb_off + bi]
            if blen >= 4 and caller_bytes[cb_off + bi + 1] == 0x00 and caller_bytes[cb_off + bi + 2] == 0x02:
                # Corrupt arity byte from 2 to 1
                mut_caller[cb_off + bi + 2] = 0x01
                mutated = True
                break
    require(mutated, "could not find op_Addition MemberRef in caller PE")
    p5 = out / "tamper_caller.dll"
    p5.write_bytes(mut_caller)
    return tampers, p5


def verify(hosts: Path, runtime: Path, out: Path, source: Path) -> None:
    out.mkdir(parents=True, exist_ok=False)

    fx = [runtime / name for name in IMAGES]
    for p in fx:
        require(sha256(p) == IMAGES[p.name], f"framework digest mismatch: {p}")

    dll, tsv, row_map = build_caller(out, source)
    caller_sha = sha256(dll)

    # 1. Positive dual-host forward & reverse
    fwd_ops, fwd_mng = check_positive(hosts, fx, dll, tsv, out, "forward")
    rev_ops, rev_mng = check_positive(hosts, fx[::-1], dll, tsv, out, "reverse")
    require(fwd_ops == rev_ops and fwd_mng == rev_mng, "forward vs reverse audit mismatch")

    # 2. Refusal: missing CoreLib (System.Runtime.dll only)
    ref_dir = out / "refusal"
    ref_dir.mkdir()
    missing_cases = ref_dir / "missing_core.tsv"
    missing_cases.write_text(row_map["SignedArithmetic"] + "\n", encoding="utf-8")
    res, raw_l, mng_l = run_dual(hosts, [fx[0]], dll, missing_cases, ref_dir, "missing-core")
    require(res.returncode == 1 and not raw_l and not mng_l, "missing CoreLib must fail closed pre-execution")
    require("status=5" in res.stderr, f"missing CoreLib expected status=5: {res.stderr}")
    print("PASS refusal missing-core (pre-execution, 0 trace, 0 managed, status=5)", flush=True)

    # 3. Refusal: tampered CoreLib copies & tampered caller PE
    tampers, tampered_caller = build_tampers(fx[1], dll, ref_dir)
    for label, bad_core, method_name, expected_status in tampers:
        cases = ref_dir / f"{label}.tsv"
        cases.write_text(row_map[method_name] + "\n", encoding="utf-8")
        res, raw_l, mng_l = run_dual(hosts, [fx[0], bad_core], dll, cases, ref_dir, label)
        require(res.returncode == 1 and not raw_l and not mng_l,
                f"{label} must fail closed pre-execution (raw={len(raw_l)}, mng={len(mng_l)})")
        require(f"status={expected_status}" in res.stderr,
                f"{label} expected status={expected_status}: {res.stderr[:400]}")
        print(f"PASS refusal {label} (pre-execution, 0 trace, 0 managed, status={expected_status})", flush=True)

    tc_cases = ref_dir / "tamper-caller.tsv"
    tc_cases.write_text(row_map["SignedArithmetic"] + "\n", encoding="utf-8")
    res, raw_l, mng_l = run_dual(hosts, fx, tampered_caller, tc_cases, ref_dir, "tamper-caller")
    require(res.returncode == 1 and not raw_l and not mng_l, "tamper-caller must fail closed pre-execution")
    require("status=3" in res.stderr or "status=5" in res.stderr, f"tamper-caller bad status: {res.stderr[:400]}")
    print("PASS refusal tamper-caller (pre-execution, 0 trace, 0 managed)", flush=True)

    # 4. Same-context recovery on BOTH hosts
    rec_dir = out / "recovery"
    rec_dir.mkdir()
    rec_tsv = rec_dir / "rec.tsv"
    rec_tsv.write_text(row_map["SignedArithmetic"] + "\n" + row_map["RecoveryControl"] + "\n", encoding="utf-8")
    for label, deps, app in (
        ("recovery-missing-core", [fx[0]], dll),
        ("recovery-tampered-core", [fx[0], tampers[1][1]], dll),
        ("recovery-tampered-caller", fx, tampered_caller),
    ):
        res, raw_l, mng_l = run_dual(hosts, deps, app, rec_tsv, rec_dir, label)
        require(res.returncode == 1, f"{label}: expected rc=1 because first method failed")
        require("PASS Entry::RecoveryControl 5" in res.stdout, f"{label}: RecoveryControl did not recover!")
        require("PASS Entry::SignedArithmetic 5" not in res.stdout, f"{label}: failed method unexpectedly passed")
        require(not raw_l and not mng_l, f"{label}: unexpected trace events on refused + pure control")
        print(f"PASS {label}: same-context RecoveryControl 5/5 on both hosts", flush=True)

    # 5. Re-verify source & framework immutability
    require(sha256(dll) == caller_sha, "caller PE mutated")
    for p in fx:
        require(sha256(p) == IMAGES[p.name], f"framework image mutated: {p}")
    print("WIDE_INTEGER_OPS_ALL_PASS", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("WideIntegerOps.cs.in"))
    args = parser.parse_args()
    verify(args.hosts, args.runtime, args.out, args.source)
