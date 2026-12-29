"""Verify System.Collections.BitArray original .NET 10.0.14 CoreLib IL execution.

Runs dual-host differential checks (priority_plain + bcl_audit_host), forward &
reverse load orders, full managed IL trace verification via linked_events.parse_events
and joint_pe.Image.site, pre-execution refusal & PE-tamper matrix, C ABI recovery,
and bare-load + linked-load BitSet32 compatibility.
"""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys

REPO = Path(__file__).resolve().parents[3]
sys.path[:0] = [
    str(REPO / "tests/compat/bcl_audit"),
    str(REPO / "tools/compat/bcl_audit"),
]
from joint_pe import Image
from linked_events import LinkedEvent, LinkedFrame, parse_events
from migration import require

FX_VER = "10.0.14"
SDK_VER = "10.0.403"
PINNED = {
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    "System.Collections.dll": "78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d",
}
CORE_SHA = PINNED["System.Private.CoreLib.dll"]
COL_SHA = PINNED["System.Collections.dll"]

# All 27 public BitArray CoreLib MethodDef tokens (verified dynamically against CoreLib PE)
PUBLIC_BITARRAY_NAMES = [
    (".ctor", "20010108"),
    (".ctor", "2002010802"),
    (".ctor", "2001011d05"),
    (".ctor", "2001011d02"),
    (".ctor", "2001011d08"),
    (".ctor", "20010112a974"),
    ("get_Item", "20010208"),
    ("set_Item", "2002010802"),
    ("Get", "20010208"),
    ("Set", "2002010802"),
    ("SetAll", "20010102"),
    ("And", "200112a97412a974"),
    ("Or", "200112a97412a974"),
    ("Xor", "200112a97412a974"),
    ("Not", "200012a974"),
    ("RightShift", "200112a97408"),
    ("LeftShift", "200112a97408"),
    ("get_Length", "200008"),
    ("set_Length", "20010108"),
    ("CopyTo", "2002011281d008"),
    ("HasAllSet", "200002"),
    ("HasAnySet", "200002"),
    ("get_Count", "200008"),
    ("get_SyncRoot", "20001c"),
    ("get_IsSynchronized", "200002"),
    ("get_IsReadOnly", "200002"),
    ("Clone", "20001c"),
]


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def compile_cs(dotnet: Path, src: Path, out_dir: Path, name: str) -> Path:
    compiler = dotnet.parent / "sdk" / SDK_VER / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX_VER / "ref/net10.0"
    dll = out_dir / f"{name}.dll"
    cfg = {
        "runtimeOptions": {
            "tfm": "net10.0",
            "rollForward": "Disable",
            "framework": {"name": "Microsoft.NETCore.App", "version": FX_VER},
        }
    }
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    dst_cs = out_dir / f"{name}.cs"
    if src.resolve() != dst_cs.resolve():
        shutil.copyfile(src, dst_cs)
    subprocess.run(
        [
            str(dotnet), str(compiler), "-nologo", "-nostdlib+", "-langversion:14",
            "-noconfig", "-optimize+", "-warnaserror+", "-deterministic+",
            f"-out:{dll.name}", *[f"-r:{r}" for r in sorted(refs.glob("*.dll"))], dst_cs.name,
        ],
        cwd=out_dir, check=True, timeout=120,
    )
    return dll


def run_host(host: Path, deps: list[Path], caller: Path, oracle: Path,
             trace_prefix: Path | None = None):
    cmd = [str(host)]
    for d in deps:
        cmd += ["--load", str(d)]
    cmd += [str(caller), str(oracle)]
    if trace_prefix is not None:
        cmd += [str(trace_prefix) + "-raw.tsv", str(trace_prefix) + "-managed.tsv"]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    return r.returncode, r.stdout, r.stderr


def run_dual(hosts: Path, deps: list[Path], caller: Path, oracle: Path,
             out_dir: Path, label: str):
    plain = hosts / "priority_plain.exe"
    audit = hosts / "bcl_audit_host.exe"
    prefix = out_dir / label
    p_res = run_host(plain, deps, caller, oracle)
    a_res = run_host(audit, deps, caller, oracle, prefix)
    require(p_res == a_res,
            f"dual-host mismatch for {label}:\nPLAIN={p_res}\nAUDIT={a_res}")
    return a_res, prefix


def audit_trace(app_path: Path, core_path: Path, prefix: Path):
    raw_path = Path(str(prefix) + "-raw.tsv")
    mgd_path = Path(str(prefix) + "-managed.tsv")
    raw_rows = [ln.split("\t") for ln in raw_path.read_text(encoding="utf-8").splitlines() if ln.strip()]
    mgd_rows = [ln.split("\t") for ln in mgd_path.read_text(encoding="utf-8").splitlines() if ln.strip()]

    # Verify ZERO legacy Builtin::BitCollections native dispatches!
    # In raw.tsv, column 2 is hex opcode or 1xxxx (0x10000 + Builtin ordinal).
    # Verify no BitCollections builtin code fired on any Entry::* BitArray case.
    # Determine exact Builtin::BitCollections code dynamically from plan.h!
    plan_h = (REPO / "src/vm/typed/plan.h").read_text(encoding="utf-8")
    enum_body = plan_h.split("enum class Builtin")[1].split("};")[0].split("{", 1)[1]
    builtins = [tok.strip().split("=")[0].strip() for tok in enum_body.split(",") if tok.strip() and not tok.strip().startswith("//")]
    # Filter inline comments cleanly
    cleaned = []
    for line in enum_body.splitlines():
        line = line.split("//", 1)[0]
        for tok in line.split(","):
            t = tok.strip()
            if t:
                cleaned.append(t.split("=")[0].strip())
    bit_col_code = f"{0x10000 + cleaned.index('BitCollections'):X}"
    legacy_bits = [r for r in raw_rows if len(r) > 2 and r[2].upper() == bit_col_code]
    require(not legacy_bits, f"legacy Builtin::BitCollections ({bit_col_code}) dispatch found: {legacy_bits[:3]}")

    app = Image(app_path, digest(app_path))
    core = Image(core_path, CORE_SHA)
    try:
        # Resolve exact CoreLib tokens for BitArray public methods & IBinaryOp constrained virtual dispatches
        pub_tokens = {}
        n2, n6 = core.counts[2], core.counts[6]
        ba_rid = 0
        for r in range(1, n2 + 1):
            row = core.row(2, r)
            if core.string(row[1]) == "BitArray" and core.string(row[2]) == "System.Collections":
                ba_rid = r
                break
        require(ba_rid != 0, "BitArray TypeDef missing in CoreLib")
        m_start = core.row(2, ba_rid)[5]
        m_end = core.row(2, ba_rid + 1)[5] if ba_rid < n2 else n6 + 1
        for m in range(m_start, m_end):
            tok = f"{0x06000000 | m:08X}"
            md = core.method(tok)
            key = (md.name, md.signature.hex())
            if key in PUBLIC_BITARRAY_NAMES:
                pub_tokens[key] = tok
        require(len(pub_tokens) == len(PUBLIC_BITARRAY_NAMES),
                f"expected {len(PUBLIC_BITARRAY_NAMES)} public BitArray tokens, found {len(pub_tokens)}")

        # PE-verified constrained virtual dispatches inside BitArray::Invoke -> *BinaryOp::Invoke
        vcalls = {
            (CORE_SHA, "0600A08D", "IL_00E4", "0600A0AB", CORE_SHA, "0600A0A3", "System.Collections.BitArray+AndBinaryOp::Invoke"),
            (CORE_SHA, "0600A08D", "IL_00E4", "0600A0AB", CORE_SHA, "0600A0A5", "System.Collections.BitArray+OrBinaryOp::Invoke"),
            (CORE_SHA, "0600A08D", "IL_00E4", "0600A0AB", CORE_SHA, "0600A0A7", "System.Collections.BitArray+XorBinaryOp::Invoke"),
            (CORE_SHA, "0600A08D", "IL_00E4", "0600A0AB", CORE_SHA, "0600A0A9", "System.Collections.BitArray+NotBinaryOp::Invoke"),
            # Standard CoreLib virtual calls from String.Contains/StartsWith/Format/interpolation in test assertions
            (CORE_SHA, "06000ACA", "IL_0001", "06000ACB", CORE_SHA, "060008DB", "System.RuntimeType::IsPrimitiveImpl"),
            (CORE_SHA, "06000ACC", "IL_0001", "06000ACD", CORE_SHA, "06000880", "System.RuntimeType::IsValueTypeImpl"),
            (CORE_SHA, "0600812F", "IL_000B", "06000B0D", CORE_SHA, "060008C0", "System.RuntimeType::get_TypeHandle"),
            (CORE_SHA, "060080FA", "IL_001C", "060007C3", CORE_SHA, "060007C5", "System.RuntimeFieldInfoStub::System.IRuntimeFieldInfo.get_Value"),
            (CORE_SHA, "06008170", "IL_000A", "06000B0D", CORE_SHA, "060008C0", "System.RuntimeType::get_TypeHandle"),
            (CORE_SHA, "060082BC", "IL_0034", "06000AC7", CORE_SHA, "06000882", "System.RuntimeType::get_IsEnum"),
            (CORE_SHA, "060082BC", "IL_00B8", "060018D5", CORE_SHA, "06001662", "System.Int32::TryFormat"),
        }
        frames = list(parse_events(mgd_rows, virtual_calls=vcalls))
        require(len(frames) > 0, "no linked frames recorded")

        # Negative tamper check: truncating one closing event MUST fail parse_events
        tamper_failed = False
        try:
            list(parse_events(mgd_rows[:-1], virtual_calls=vcalls))
        except ValueError:
            tamper_failed = True
        require(tamper_failed, "parse_events failed to reject truncated managed.tsv")

        # Validate every BitArray root and nested event against actual PE instruction sites
        entered = Counter()
        services = Counter()
        throws = Counter()
        root_entries = Counter()
        ba_frame_count = 0

        for item in frames:
            if not isinstance(item, LinkedFrame):
                continue
            if not item.row[7].startswith("System.Collections.BitArray::"):
                continue
            ba_frame_count += 1
            root_entries[item.row[6]] += 1
            for ev in item.events():
                entry, src, caller, site, operand, dst, token, symbol = ev.row
                require(src in (app.sha, CORE_SHA) and dst == CORE_SHA, f"bad image in {ev}")
                if ev.event == "throw":
                    throws[(caller, site)] += 1
                    continue
                owner = app if src == app.sha else core
                owner.site(caller, site, operand)
                md = core.method(token)
                require(symbol == md.full_name, f"symbol mismatch: {symbol} vs {md.full_name}")
                if ev.event == "enter":
                    require(md.ordinary_il(), f"non-IL enter: {symbol}")
                    entered[symbol] += 1
                elif ev.event == "service":
                    services[symbol] += 1

        # Confirm ALL 27 public BitArray methods were entered via genuine CoreLib IL
        missing_pub = [k for k, tok in pub_tokens.items() if root_entries[tok] == 0]
        require(not missing_pub, f"unexercised public BitArray entrypoints: {missing_pub}")

        # Confirm key nested CoreLib IL helpers & BinaryOps executed
        required_nested = [
            "System.Collections.BitArray::ClearHighExtraBits",
            "System.Collections.BitArray::Invoke",
            "System.Collections.BitArray::AllocateByteArray",
            "System.Collections.BitArray::GetAlignedByteArrayLength",
            "System.Collections.BitArray::GetByteArrayLengthFromBitLength",
            "System.Collections.BitArray::GetInt32ArrayLengthFromBitLength",
            "System.Collections.BitArray::RoundUpToMultipleSizeOfInt32",
            "System.Collections.BitArray::ReverseIfBE",
            "System.Collections.BitArray::ThrowArgumentOutOfRangeException",
            "System.Collections.BitArray+AndBinaryOp::Invoke",
            "System.Collections.BitArray+OrBinaryOp::Invoke",
            "System.Collections.BitArray+XorBinaryOp::Invoke",
            "System.Collections.BitArray+NotBinaryOp::Invoke",
            "System.Math::DivRem",
            "System.Math::Min",
            "System.ArgumentNullException::ThrowIfNull",
            "System.ArgumentNullException::Throw",
            "System.ArgumentOutOfRangeException::ThrowIfNegative",
            "System.ArgumentOutOfRangeException::ThrowNegative",
            "System.Int32::IsNegative",
            "System.Array::Empty",
            "System.Array::Resize",
            "System.Array::Fill",
            "System.MemoryExtensions::AsSpan",
            "System.MemoryExtensions::ContainsAnyExcept",
            "System.MemoryExtensions::IndexOfAnyExcept",
            "System.Runtime.InteropServices.MemoryMarshal::Cast",
            "System.Runtime.InteropServices.MemoryMarshal::AsBytes",
            "System.Runtime.InteropServices.MemoryMarshal::GetReference",
            "System.Buffer::Memmove",
            "System.Span`1::op_Implicit",
            "System.Span`1::Slice",
            "System.Span`1::CopyTo",
            "System.Span`1::Clear",
            "System.Span`1::Fill",
            "System.ReadOnlySpan`1::op_Implicit",
            "System.ReadOnlySpan`1::CopyTo",
            "System.Runtime.Intrinsics.Vector256`1::get_Count",
        ]
        missing_nested = [s for s in required_nested if entered[s] == 0]
        require(not missing_nested, f"missing nested CoreLib IL calls: {missing_nested}")

        # Confirm physical CoreLib throw sites
        required_throws = [
            ("06000C9D", "IL_0006"),  # ArgumentNullException.Throw
            ("06000CA8", "IL_001D"),  # ArgumentOutOfRangeException.ThrowNegative
            ("0600A0A1", "IL_0015"),  # BitArray.ThrowArgumentOutOfRangeException
            ("0600A08D", "IL_0049"),  # BitArray.Invoke length mismatch
            ("0600A092", "IL_002E"),  # CopyTo multi-dim
            ("0600A092", "IL_005D"),  # CopyTo short int[]
            ("0600A092", "IL_00FF"),  # CopyTo short byte[]
            ("0600A092", "IL_0189"),  # CopyTo short bool[]
            ("0600A092", "IL_04E5"),  # CopyTo unsupported object[]
        ]
        missing_throws = [t for t in required_throws if throws[t] == 0]
        require(not missing_throws, f"missing physical CoreLib throw sites: {missing_throws}")

        return ba_frame_count, len(entered), sum(entered.values()), sum(services.values()), sum(throws.values())
    finally:
        app.close()
        core.close()


def make_tampered_collections_version(src: Path, dst: Path):
    data = bytearray(src.read_bytes())
    # Mutate Assembly table MajorVersion (10 -> 11): find exact assembly row via joint_pe
    img = Image(src, digest(src))
    try:
        # Assembly table is table 32 (0x20), row 1: HashAlgId(4), MajorVersion(2)
        off = img.tables[32][0] + 4
        major = struct.unpack_from("<H", data, off)[0]
        require(major == 10, f"unexpected System.Collections MajorVersion={major}")
        struct.pack_into("<H", data, off, 11)
    finally:
        img.close()
    dst.write_bytes(data)


def make_tampered_collections_export(src: Path, dst: Path):
    data = bytearray(src.read_bytes())
    needle = b"BitArray\x00"
    pos = data.find(needle)
    require(pos != -1, "BitArray export string not found")
    data[pos + 7] = ord("X")
    dst.write_bytes(data)


def make_tampered_corelib_il(src: Path, dst: Path, token_hex: str, offset_in_il: int, new_byte: int):
    data = bytearray(src.read_bytes())
    img = Image(src, digest(src))
    try:
        md = img.method(token_hex)
        pos = img.offset(md.rva)
        # Tiny or Fat header
        hdr_len = 1 if (data[pos] & 3) == 2 else ((data[pos + 1] >> 4) * 4)
        data[pos + hdr_len + offset_in_il] = new_byte
    finally:
        img.close()
    dst.write_bytes(data)


def run_refusal_matrix(hosts: Path, runtime: Path, caller: Path, oracle: Path, out_dir: Path):
    rt = runtime / "System.Runtime.dll"
    core = runtime / "System.Private.CoreLib.dll"
    col = runtime / "System.Collections.dll"

    # Single-row oracle for fast refusal testing
    one_oracle = out_dir / "one_oracle.tsv"
    first_line = oracle.read_text(encoding="utf-8").splitlines()[0]
    one_oracle.write_text(first_line + "\n", encoding="utf-8")

    tamper_dir = out_dir / "tampered"
    tamper_dir.mkdir(exist_ok=True)
    col_ver = tamper_dir / "col_badver.dll"
    col_exp = tamper_dir / "col_badexp.dll"
    core_op = tamper_dir / "core_badop.dll"
    core_br = tamper_dir / "core_badbr.dll"
    make_tampered_collections_version(col, col_ver)
    make_tampered_collections_export(col, col_exp)
    make_tampered_corelib_il(core, core_op, "0600A086", 0, 0xFF)   # invalid opcode in BitArray.Get
    make_tampered_corelib_il(core, core_br, "0600A091", 0x1C, 0x01)  # misaligned branch in BitArray.set_Length

    cases = [
        ("missing_collections", [rt, core]),
        ("missing_corelib", [rt, col]),
        ("missing_runtime", [core, col]),
        ("dup_collections", [rt, core, col, col]),
        ("dup_corelib", [rt, core, core, col]),
        ("tampered_col_version", [rt, core, col_ver]),
        ("tampered_col_export", [rt, core, col_exp]),
        ("tampered_core_opcode", [rt, core_op, col]),
        ("tampered_core_branch", [rt, core_br, col]),
    ]
    for name, deps in cases:
        (rc, stdout, stderr), prefix = run_dual(hosts, deps, caller, one_oracle, out_dir, f"refuse_{name}")
        require(rc != 0 and "PASS " not in stdout, f"refusal {name} unexpectedly passed: rc={rc}\n{stdout}\n{stderr}")
        mgd = Path(str(prefix) + "-managed.tsv")
        mgd_text = mgd.read_text(encoding="utf-8").strip() if mgd.exists() else ""
        ba_rows = [r for r in mgd_text.splitlines() if "BitArray" in r]
        require(not ba_rows, f"refusal {name} executed BitArray IL before refusing: {ba_rows[:2]}")
    return len(cases)


def verify_bitset32_regression(dotnet: Path, hosts: Path, runtime: Path, out_dir: Path):
    bs_dir = out_dir / "bitset32"
    bs_dir.mkdir(exist_ok=True)
    # Build standalone BitSet32 harness matching Priority.csproj inputs
    src = (REPO / "tests/compat/priority/BitSet32.cs").read_text(encoding="utf-8")
    harness = src + r"""
public static class BitSet32Harness
{
    public static void Main()
    {
        System.Globalization.CultureInfo.CurrentCulture =
            System.Globalization.CultureInfo.CurrentUICulture =
            System.Globalization.CultureInfo.InvariantCulture;
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] cases = [
            BitSet32Cases.Resize, BitSet32Cases.Flags, BitSet32Cases.Logical,
            BitSet32Cases.Truncate, BitSet32Cases.BooleanArray, BitSet32Cases.Edges,
            BitSet32Cases.BitCursor, BitSet32Cases.PackedCrossings,
            BitSet32Cases.PrimitiveCopy, BitSet32Cases.CursorChanges,
            BitSet32Cases.ArgumentEdges
        ];
        foreach (var f in cases)
            Console.WriteLine("BitSet32Cases\t" + f.Method.Name + "\t" + string.Join("\t", Array.ConvertAll(inputs, f)));
    }
}
"""
    cs = bs_dir / "BitSet32Harness.cs"
    cs.write_text(harness, encoding="utf-8")
    dll = compile_cs(dotnet, cs, bs_dir, "BitSet32Harness")
    oracle = bs_dir / "oracle.tsv"
    p = subprocess.run([str(dotnet), str(dll)], cwd=bs_dir, capture_output=True, text=True, check=True, timeout=90)
    oracle.write_text(p.stdout, encoding="utf-8")

    # 1. Bare standalone load (no framework DLLs -> legacy native intact)
    (rc_bare, out_bare, err_bare), _ = run_dual(hosts, [], dll, oracle, bs_dir, "bare")
    require(rc_bare == 0 and not err_bare and "methods=11 rows=55 exceptions=0" in out_bare,
            f"BitSet32 bare failed: rc={rc_bare}\n{out_bare}\n{err_bare}")

    # 2. Linked framework load (Runtime + CoreLib + Collections -> CoreLib IL BitArray + synced GetEnumerator/Queue)
    deps = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll", runtime / "System.Collections.dll"]
    (rc_lnk, out_lnk, err_lnk), prefix = run_dual(hosts, deps, dll, oracle, bs_dir, "linked")
    require(rc_lnk == 0 and not err_lnk and "methods=11 rows=55 exceptions=0" in out_lnk,
            f"BitSet32 linked failed: rc={rc_lnk}\n{out_lnk}\n{err_lnk}")
    mgd = Path(str(prefix) + "-managed.tsv").read_text(encoding="utf-8").splitlines()
    ba_events = [r for r in mgd if "System.Collections.BitArray::" in r]
    require(len(ba_events) > 100, f"BitSet32 linked expected CoreLib BitArray frames, got {len(ba_events)}")
    return len(ba_events)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("BitArrayCases.cs.in"))
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", type=Path, default=None)
    parser.add_argument("--recovery-exe", type=Path, default=None)
    opts = parser.parse_args()

    hosts = opts.hosts.resolve()
    runtime = opts.runtime.resolve()
    out = opts.out.resolve()
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    for fn, sha in PINNED.items():
        require(digest(runtime / fn) == sha, f"framework digest mismatch for {fn}")

    dotnet = Path(shutil.which("dotnet")).resolve()
    caller = compile_cs(dotnet, opts.source.resolve(), out, "BitArrayCases")
    oracle = out / "oracle.tsv"
    p = subprocess.run([str(dotnet), str(caller)], cwd=out, capture_output=True, text=True, check=True, timeout=90)
    oracle.write_text(p.stdout, encoding="utf-8")
    rows = [ln.split("\t") for ln in p.stdout.splitlines()]
    require(len(rows) == 9, f"expected 9 oracle rows, got {len(rows)}")
    for r in rows:
        if r[1] == "ExceptionParity":
            require(all(v == "67108863" for v in r[2:]), f"bad ExceptionParity oracle: {r}")
        if r[1] == "ClonePropsGc":
            require(all(v == "127" for v in r[2:]), f"bad ClonePropsGc oracle: {r}")

    fwd = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll", runtime / "System.Collections.dll"]
    rev = list(reversed(fwd))

    if opts.baseline is not None:
        b_rc, b_out, b_err = run_host(opts.baseline / "bcl_audit_host.exe", fwd, caller, oracle, out / "baseline")
        require(b_rc == 1 and "actual=33816576" in b_err, f"unexpected baseline behavior: rc={b_rc}\n{b_out}\n{b_err}")
        b_mgd = (out / "baseline-managed.tsv").read_text(encoding="utf-8") if (out / "baseline-managed.tsv").exists() else ""
        require("System.Collections.BitArray::" not in b_mgd, "baseline unexpectedly had BitArray managed IL")
        print("PASS baseline frozenNY20 reproduced: rc=1 ExceptionParity actual=33816576 (expected=67108863), 0 CoreLib BitArray frames")

    (rc_f, out_f, err_f), pref_f = run_dual(hosts, fwd, caller, oracle, out, "fwd")
    require(rc_f == 0 and not err_f and "methods=9 rows=45 exceptions=0" in out_f,
            f"forward run failed: rc={rc_f}\n{out_f}\n{err_f}")
    (rc_r, out_r, err_r), pref_r = run_dual(hosts, rev, caller, oracle, out, "rev")
    require(rc_r == 0 and not err_r and out_r == out_f,
            f"reverse run mismatch: rc={rc_r}\n{out_r}\n{err_r}")

    ba_f, uniq_f, tot_f, svc_f, thr_f = audit_trace(caller, runtime / "System.Private.CoreLib.dll", pref_f)
    ba_r, uniq_r, tot_r, svc_r, thr_r = audit_trace(caller, runtime / "System.Private.CoreLib.dll", pref_r)
    require((ba_f, uniq_f, tot_f, svc_f, thr_f) == (ba_r, uniq_r, tot_r, svc_r, thr_r),
            "forward and reverse trace stats differed")
    print(f"PASS BitArray forward+reverse dual-host: 45/45 rows, 27/27 public methods, {ba_f} BitArray roots, "
          f"{uniq_f} distinct CoreLib IL methods ({tot_f} enters, {svc_f} services, {thr_f} throws)")

    n_ref = run_refusal_matrix(hosts, runtime, caller, oracle, out)
    print(f"PASS refusal+PE-tamper matrix: {n_ref}/{n_ref} cases cleanly refused dual-host with 0 BitArray IL events")

    if opts.recovery_exe is not None:
        r = subprocess.run([str(opts.recovery_exe), str(fwd[0]), str(fwd[1]), str(fwd[2]), str(caller)],
                           capture_output=True, text=True, timeout=90)
        require(r.returncode == 0 and "PASS bit_array_recovery" in r.stdout,
                f"C ABI recovery failed: rc={r.returncode}\n{r.stdout}\n{r.stderr}")
        print(r.stdout.strip())

    bs_events = verify_bitset32_regression(dotnet, hosts, runtime, out)
    print(f"PASS BitSet32 regression dual-host: bare 55/55 + linked 55/55 ({bs_events} CoreLib BitArray events)")


if __name__ == "__main__":
    main()
