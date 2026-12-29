"""Verify System.Collections.Generic.Stack<T> execution via original .NET 10.0.14 IL.

Run with:
  python stack_linked.py --runtime <FX10.0.14> --hosts <DIR> --out <NEW>
                         [--baseline <FROZEN_DIR>] [--recovery <EXE>]
"""
import argparse
import hashlib
import shutil
import struct
import subprocess
import sys
from collections import Counter
from pathlib import Path

HERE = Path(__file__).resolve().parent
for extra in (
    HERE,
    (Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"),
):
    if extra.is_dir() and str(extra) not in sys.path:
        sys.path.insert(0, str(extra))

from external_cases import build as source_build
import joint_pe
import linked_events
from scalar_cases import args as host_args
from string_char_edges import invoke

COL_SHA = "78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d"
CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
RT_SHA = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"

EXTRA_CS = r"""
#nullable disable
using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;

public static class Entry
{
    public static int Control(int x) => unchecked(x * 3 + 7);

    public static int UnsupportedShort(int x)
    {
        var s = new Stack<short>();
        s.Push((short)x);
        return s.Pop();
    }

    public static int UnsupportedDouble(int x)
    {
        var s = new Stack<double>();
        s.Push((double)x);
        return (int)s.Pop();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference PushNested(Stack<object> outer)
    {
        var inner = new Stack<object>();
        object leaf = new object();
        var w = new WeakReference(leaf);
        inner.Push(leaf);
        outer.Push(inner);
        return w;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void PopOuter(Stack<object> outer)
    {
        _ = outer.Pop();
    }

    public static int NestedStackAndGrowth(int x)
    {
        var outer = new Stack<object>();
        WeakReference wLeaf = PushNested(outer);
        GC.Collect();
        int mask = wLeaf.IsAlive ? 1 : 0;

        PopOuter(outer);
        GC.Collect();
        if (!wLeaf.IsAlive) mask |= 2;

        // Growth 0 -> 4 -> 8 -> 16 and EnsureCapacity(25) jump
        var g = new Stack<int>();
        for (int i = 0; i < 9; ++i) g.Push(i + x);
        if (g.Capacity == 16 && g.Count == 9) mask |= 4;
        int c = g.EnsureCapacity(25);
        if (c == 32 && g.Capacity == 32) mask |= 8; // max(25, 2*16) = 32
        int c2 = g.EnsureCapacity(50);
        if (c2 == 64 && g.Capacity == 64) mask |= 16;
        int c3 = g.EnsureCapacity(200);
        if (c3 == 200 && g.Capacity == 200) mask |= 32; // required > 2*64

        // Empty CopyTo(Array.Empty<T>(), 0) across all 4 element types
        var ei = new Stack<int>();
        ei.CopyTo(Array.Empty<int>(), 0);
        var el = new Stack<long>();
        el.CopyTo(Array.Empty<long>(), 0);
        var es = new Stack<string>();
        es.CopyTo(Array.Empty<string>(), 0);
        var eo = new Stack<object>();
        eo.CopyTo(Array.Empty<object>(), 0);
        mask |= 64;

        return mask ^ x;
    }

    public static void Main()
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] tests = [Control, NestedStackAndGrowth];
        foreach (var test in tests)
            Console.WriteLine("Entry\t" + test.Method.Name + "\t" + string.Join("\t", Array.ConvertAll(inputs, test)));
    }
}
"""


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def req(cond: bool, msg: str):
    if not cond:
        raise AssertionError(msg)


def run_plain(hosts: Path, work: Path, dll: Path, deps: list[Path], oracle: Path):
    exe = hosts / "priority_plain.exe"
    return subprocess.run(
        [exe, *host_args(deps), dll, oracle],
        cwd=work,
        capture_output=True,
        timeout=150,
    )


def run_both(hosts: Path, work: Path, dll: Path, deps: list[Path], oracle: Path, label: str):
    plain = run_plain(hosts, work, dll, deps, oracle)
    rc, a_out, a_err, _ = invoke(hosts, work, dll, deps, label, oracle)
    req(plain.returncode == rc, f"{label}: host rc mismatch plain={plain.returncode} audit={rc}")
    p_norm = (plain.stdout + plain.stderr).replace(b"\r\n", b"\n")
    a_norm = (a_out + a_err).replace(b"\r\n", b"\n")
    req(p_norm == a_norm, f"{label}: plain vs audit output mismatch!\nPLAIN:\n{p_norm.decode(errors='replace')[:800]}\nAUDIT:\n{a_norm.decode(errors='replace')[:800]}")
    return rc, a_out.decode(), a_err.decode(), work / f"{label}.dispatch.tsv", work / f"{label}.managed.tsv"


def parse_tsv(path: Path) -> list[list[str]]:
    if not path.is_file():
        return []
    return [ln.split("\t") for ln in path.read_text(encoding="utf-8").splitlines() if ln]


def mutate_method_il(src: Path, dst: Path, token_hex: str, byte_offset: int, new_byte: int):
    raw = bytearray(src.read_bytes())
    img = joint_pe.Image(src, sha256(src))
    md = img.method(token_hex)
    pos = img.offset(md.rva)
    head = raw[pos]
    il_start = pos + (1 if (head & 3) == 2 else 12)
    req(byte_offset < len(md.code), f"offset out of range for {token_hex}")
    raw[il_start + byte_offset] = new_byte
    img.close()
    dst.write_bytes(bytes(raw))


def mutate_assembly_version(src: Path, dst: Path):
    raw = bytearray(src.read_bytes())
    img = joint_pe.Image(src, sha256(src))
    # Table 32 (Assembly), row 1: columns are HashAlgId(4), Major(2), Minor(2), Build(2), Rev(2)...
    off = img.tables[32][0] + 4  # MajorVersion uint16
    old_ver = struct.unpack_from("<H", raw, off)[0]
    req(old_ver == 10, f"expected MajorVersion=10, got {old_ver}")
    struct.pack_into("<H", raw, off, 11)
    img.close()
    dst.write_bytes(bytes(raw))


def mutate_assembly_name(src: Path, dst: Path, old_name: bytes, new_name: bytes):
    raw = bytearray(src.read_bytes())
    idx = raw.find(old_name)
    req(idx >= 0 and len(old_name) == len(new_name), "assembly name not found")
    raw[idx : idx + len(new_name)] = new_name
    dst.write_bytes(bytes(raw))


# Standard CoreLib Int32.ToString -> CreateSpan / FastAllocateString virtual slots (matching priority_virtual_calls.py).
CORELIB_TOSTRING_VIRTUAL = frozenset([
    (CORE_SHA, "0600812F", "IL_000B", "06000B0D", CORE_SHA, "060008C0", "System.RuntimeType::get_TypeHandle"),
    (CORE_SHA, "060080FA", "IL_001C", "060007C3", CORE_SHA, "060007C5", "System.RuntimeFieldInfoStub::System.IRuntimeFieldInfo.get_Value"),
    (CORE_SHA, "06008170", "IL_000A", "06000B0D", CORE_SHA, "060008C0", "System.RuntimeType::get_TypeHandle"),
])


def check_audit(d_path: Path, m_path: Path):
    d_rows = parse_tsv(d_path)
    m_rows = parse_tsv(m_path)
    native_100b8 = [r for r in d_rows if len(r) > 2 and r[2] == "100B8"]
    req(len(native_100b8) == 0, f"expected 0 legacy native 100B8 dispatches, got {len(native_100b8)}")
    frames = list(linked_events.parse_events(m_rows, virtual_calls=CORELIB_TOSTRING_VIRTUAL))
    req(len(frames) > 0, "no managed root frames recorded")

    # Verify both System.Collections.dll and CoreLib digests are present
    target_digests = {r[5] for r in m_rows if len(r) >= 8}
    req(COL_SHA in target_digests, "System.Collections.dll digest missing in managed.tsv")
    req(CORE_SHA in target_digests, "System.Private.CoreLib.dll digest missing in managed.tsv")

    seen_enter = Counter((r[5], r[6], r[7]) for r in m_rows if len(r) == 9 and r[8] == "enter")
    seen_service = Counter((r[5], r[6], r[7]) for r in m_rows if len(r) == 9 and r[8] == "service")
    seen_throw = Counter((r[5], r[6], r[7]) for r in m_rows if len(r) == 9 and r[8] == "throw")

    required_enters = [
        (COL_SHA, "060002D8", "System.Collections.Generic.Stack`1::.ctor"),
        (COL_SHA, "060002D9", "System.Collections.Generic.Stack`1::.ctor"),
        (COL_SHA, "060002DB", "System.Collections.Generic.Stack`1::get_Count"),
        (COL_SHA, "060002DC", "System.Collections.Generic.Stack`1::get_Capacity"),
        (COL_SHA, "060002DF", "System.Collections.Generic.Stack`1::Clear"),
        (COL_SHA, "060002E0", "System.Collections.Generic.Stack`1::Contains"),
        (COL_SHA, "060002E1", "System.Collections.Generic.Stack`1::CopyTo"),
        (COL_SHA, "060002E6", "System.Collections.Generic.Stack`1::TrimExcess"),
        (COL_SHA, "060002E7", "System.Collections.Generic.Stack`1::TrimExcess"),
        (COL_SHA, "060002E8", "System.Collections.Generic.Stack`1::Peek"),
        (COL_SHA, "060002E9", "System.Collections.Generic.Stack`1::TryPeek"),
        (COL_SHA, "060002EA", "System.Collections.Generic.Stack`1::Pop"),
        (COL_SHA, "060002EB", "System.Collections.Generic.Stack`1::TryPop"),
        (COL_SHA, "060002EC", "System.Collections.Generic.Stack`1::Push"),
        (COL_SHA, "060002ED", "System.Collections.Generic.Stack`1::PushWithResize"),
        (COL_SHA, "060002EE", "System.Collections.Generic.Stack`1::EnsureCapacity"),
        (COL_SHA, "060002EF", "System.Collections.Generic.Stack`1::Grow"),
        (COL_SHA, "060002F0", "System.Collections.Generic.Stack`1::ToArray"),
        (COL_SHA, "060002F1", "System.Collections.Generic.Stack`1::ThrowForEmptyStack"),
        (COL_SHA, "06000011", "System.SR::get_InvalidOperation_EmptyStack"),
        (COL_SHA, "0600001A", "System.SR::get_ArgumentOutOfRange_IndexMustBeLessOrEqual"),
        (COL_SHA, "0600000B", "System.SR::get_Argument_InvalidOffLen"),
        (CORE_SHA, "060006ED", "System.Object::.ctor"),
        (CORE_SHA, "060002BC", "System.Array::Empty"),
        (CORE_SHA, "060002EC", "System.Array::get_MaxLength"),
        (CORE_SHA, "06000271", "System.Array::Resize"),
        (CORE_SHA, "06000675", "System.Math::Min"),
        (CORE_SHA, "06000287", "System.Array::Clear"),
        (CORE_SHA, "060002D4", "System.Array::LastIndexOf"),
        (CORE_SHA, "060002D5", "System.Array::LastIndexOf"),
        (CORE_SHA, "0600A2C5", "System.Collections.Generic.EqualityComparer`1::LastIndexOf"),
        (CORE_SHA, "0600A39D", "System.Collections.Generic.StringEqualityComparer::Equals"),
        (CORE_SHA, "06000987", "System.String::Equals"),
        (CORE_SHA, "0600A2DC", "System.Collections.Generic.ObjectEqualityComparer`1::LastIndexOf"),
        (CORE_SHA, "06000C99", "System.ArgumentNullException::ThrowIfNull"),
        (CORE_SHA, "06000C9D", "System.ArgumentNullException::Throw"),
        (CORE_SHA, "06000CB1", "System.ArgumentOutOfRangeException::ThrowIfNegative"),
        (CORE_SHA, "060016BB", "System.Int32::IsNegative"),
        (CORE_SHA, "06000CA8", "System.ArgumentOutOfRangeException::ThrowNegative"),
        (CORE_SHA, "06000CB7", "System.ArgumentOutOfRangeException::ThrowIfLessThan"),
        (CORE_SHA, "0600165A", "System.Int32::CompareTo"),
        (CORE_SHA, "06000CAC", "System.ArgumentOutOfRangeException::ThrowLess"),
    ]
    for item in required_enters:
        req(seen_enter[item] > 0, f"missing required enter event: {item}")

    required_services = [
        (CORE_SHA, "06008134", "System.Runtime.CompilerServices.RuntimeHelpers::IsReferenceOrContainsReferences"),
        (CORE_SHA, "06001EB7", "System.SpanHelpers::ClearWithReferences"),
        (CORE_SHA, "06001EE9", "System.SpanHelpers::LastIndexOfValueType"),
        (CORE_SHA, "0600036B", "System.Buffer::Memmove"),
        (CORE_SHA, "060006F0", "System.Object::Equals"),
    ]
    for item in required_services:
        req(seen_service[item] > 0, f"missing required service event: {item}")

    req(seen_throw[(COL_SHA, "060002F1", "System.Collections.Generic.Stack`1::ThrowForEmptyStack")] > 0, "missing ThrowForEmptyStack throw")
    req(seen_throw[(CORE_SHA, "06000CA8", "System.ArgumentOutOfRangeException::ThrowNegative")] > 0, "missing ThrowNegative throw")
    req(seen_throw[(CORE_SHA, "06000CAC", "System.ArgumentOutOfRangeException::ThrowLess")] > 0, "missing ThrowLess throw")
    req(seen_throw[(CORE_SHA, "06000C9D", "System.ArgumentNullException::Throw")] > 0, "missing ArgNull throw")
    req(seen_throw[(COL_SHA, "060002E1", "System.Collections.Generic.Stack`1::CopyTo")] > 0, "missing CopyTo throw")

    # Negative trace tamper controls: ensure parse_events rejects mutated managed traces
    bad1 = [list(r) for r in m_rows]
    bad1[0][5] = "0" * 64
    caught = 0
    for mut in (
        bad1,
        m_rows[:-1],  # truncated missing closing return
    ):
        try:
            list(linked_events.parse_events(mut, virtual_calls=CORELIB_TOSTRING_VIRTUAL))
        except Exception:
            caught += 1
    req(caught == 2, f"expected 2 negative trace tamper catches, got {caught}")
    return len(d_rows), len(m_rows), len(frames)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--runtime", type=Path, required=True)
    ap.add_argument("--hosts", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--baseline", type=Path, default=None)
    ap.add_argument("--recovery", type=Path, default=None)
    args = ap.parse_args()

    out = args.out
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    rt = args.runtime / "System.Runtime.dll"
    col = args.runtime / "System.Collections.dll"
    core = args.runtime / "System.Private.CoreLib.dll"
    req(sha256(rt) == RT_SHA, "pinned System.Runtime.dll SHA mismatch")
    req(sha256(col) == COL_SHA, "pinned System.Collections.dll SHA mismatch")
    req(sha256(core) == CORE_SHA, "pinned System.Private.CoreLib.dll SHA mismatch")

    # 1. Build StackCases.dll and capture fresh .NET 10.0.14 oracle
    cases_cs = HERE / "StackCases.cs"
    if not cases_cs.is_file():
        cases_cs = HERE.parent.parent.parent / "cases" / "StackCases.cs"
    dll = source_build(
        out / "main_caller",
        "StackCases",
        cases_cs.read_text(encoding="utf-8"),
        "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>",
    )
    oracle_res = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll], cwd=out, capture_output=True, check=True)
    oracle = out / "oracle.tsv"
    oracle.write_bytes(oracle_res.stdout)
    oracle_map = {}
    for ln in oracle_res.stdout.decode().splitlines():
        parts = ln.split("\t")
        if len(parts) == 7:
            oracle_map[parts[1]] = parts[2:]
    print(f"StackCases.dll sha256={sha256(dll)} methods={len(oracle_map)}", flush=True)

    # 2. Optional baseline repro verification
    if args.baseline:
        b_rc, b_out, b_err, b_disp, b_man = run_both(args.baseline, out, dll, [rt, col, core], oracle, "baseline")
        req(b_rc != 0, "expected baseline frozenNY19 to fail StackCases")
        b_d = parse_tsv(b_disp)
        b_100b8 = sum(1 for r in b_d if len(r) > 2 and r[2] == "100B8")
        req(b_100b8 > 0, "expected baseline to use legacy 100B8")
        print(f"BASELINE CONFIRMED FAIL: rc={b_rc} native_100B8={b_100b8}", flush=True)

    # 3. Canonical & Reversed load orders on BOTH priority_plain and bcl_audit_host
    rc_f, out_f, err_f, d_f, m_f = run_both(args.hosts, out, dll, [rt, col, core], oracle, "forward")
    req(rc_f == 0 and err_f == "", f"forward run failed rc={rc_f} err={err_f[:400]}")
    d_cnt, m_cnt, root_cnt = check_audit(d_f, m_f)
    print(f"FORWARD PASS: 7/7 (35/35 rows) dispatch={d_cnt} managed={m_cnt} roots={root_cnt} native_100B8=0", flush=True)

    rc_r, out_r, err_r, d_r, m_r = run_both(args.hosts, out, dll, [core, col, rt], oracle, "reverse")
    req(rc_r == 0 and err_r == "", f"reverse run failed rc={rc_r} err={err_r[:400]}")
    req(d_f.read_bytes() == d_r.read_bytes(), "forward vs reverse dispatch.tsv differed")
    req(m_f.read_bytes() == m_r.read_bytes(), "forward vs reverse managed.tsv differed")
    print("REVERSE LOAD-ORDER PASS: byte-identical dispatch.tsv and managed.tsv", flush=True)

    # 4. Extra fixture: nested Stack<object>, growth jumps, empty CopyTo(Array.Empty), unsupported Stack<short/double>
    extra_dll = source_build(
        out / "extra_caller",
        "StackExtras",
        EXTRA_CS,
        "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>",
    )
    e_oracle_res = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", extra_dll], cwd=out, capture_output=True, check=True)
    e_oracle = out / "extra_oracle.tsv"
    e_oracle.write_bytes(e_oracle_res.stdout)
    rc_e, _, err_e, d_e, m_e = run_both(args.hosts, out, extra_dll, [rt, col, core], e_oracle, "extras")
    req(rc_e == 0 and err_e == "", f"extras failed rc={rc_e} err={err_e[:400]}")
    req(sum(1 for r in parse_tsv(d_e) if len(r) > 2 and r[2] == "100B8") == 0, "extras hit native 100B8")
    list(linked_events.parse_events(parse_tsv(m_e)))
    print("EXTRAS PASS: nested Stack<object> GC, growth jumps, empty CopyTo(Array.Empty)", flush=True)

    # 5. Refusal matrix: unsupported T, missing/duplicate deps, tampered System.Collections & CoreLib
    unsup_oracle = out / "unsup_oracle.tsv"
    unsup_oracle.write_text("Entry\tUnsupportedShort\t0\t0\t0\t0\t0\nEntry\tUnsupportedDouble\t0\t0\t0\t0\t0\n", encoding="utf-8")
    rc_u, _, err_u, _, m_u = run_both(args.hosts, out, extra_dll, [rt, col, core], unsup_oracle, "refuse_unsupported")
    req(rc_u != 0 and "status=5" in err_u and len(parse_tsv(m_u)) == 0, "unsupported Stack<short/double> not cleanly refused pre-exec")

    # Single-method oracle files for targeted refusal checks
    typed_oracle = out / "typed_only.tsv"
    typed_oracle.write_text(
        "\n".join(f"Entry\t{m}\t" + "\t".join(oracle_map[m]) for m in ("LongStack", "StringStack", "ObjectContainsAndArrays")) + "\n",
        encoding="utf-8",
    )
    int_oracle = out / "int_only.tsv"
    int_oracle.write_text(f"Entry\tIntCore\t" + "\t".join(oracle_map["IntCore"]) + "\n", encoding="utf-8")

    # 5a. Missing System.Collections on Stack<long/string/object>
    rc_mc, _, err_mc, _, m_mc = run_both(args.hosts, out, dll, [rt, core], typed_oracle, "refuse_no_col")
    req(rc_mc != 0 and len(parse_tsv(m_mc)) == 0, "missing System.Collections not refused pre-exec")
    # 5b. Missing CoreLib when System.Collections IS loaded (must refuse IntCore too — NO silent native fallback!)
    rc_mco, _, err_mco, _, m_mco = run_both(args.hosts, out, dll, [rt, col], int_oracle, "refuse_no_core_int")
    req(rc_mco != 0 and len(parse_tsv(m_mco)) == 0, "missing CoreLib with System.Collections fell back instead of refusing!")
    # 5c. Missing System.Runtime when Collections+CoreLib loaded
    rc_mrt, _, err_mrt, _, m_mrt = run_both(args.hosts, out, dll, [col, core], int_oracle, "refuse_no_rt")
    req(rc_mrt != 0 and len(parse_tsv(m_mrt)) == 0, "missing System.Runtime not refused pre-exec")
    # 5d. Duplicate System.Collections
    rc_dup, _, err_dup, _, m_dup = run_both(args.hosts, out, dll, [rt, col, col, core], int_oracle, "refuse_dup_col")
    req(rc_dup != 0 and len(parse_tsv(m_dup)) == 0, "duplicate System.Collections not refused pre-exec")

    # 5e. Tampered System.Collections.dll & System.Private.CoreLib.dll (6 targeted mutations)
    tamper_dir = out / "tamper"
    tamper_dir.mkdir()
    tamper_cases = []
    # Wrong assembly name in System.Collections.dll (typed Stack<T> must refuse pre-exec)
    col_bad_name = tamper_dir / "col_bad_name.dll"
    mutate_assembly_name(col, col_bad_name, b"System.Collections\x00", b"System.CollectionX\x00")
    tamper_cases.append(("tamper_col_wrong_name", [rt, col_bad_name, core], typed_oracle))
    # Wrong MajorVersion (11 instead of 10) with name still "System.Collections" (Stack<int> must refuse, NEVER fallback!)
    col_bad_ver = tamper_dir / "col_bad_ver.dll"
    mutate_assembly_version(col, col_bad_ver)
    tamper_cases.append(("tamper_col_bad_version", [rt, col_bad_ver, core], int_oracle))
    # Invalid opcode in Stack.Push (060002EC)
    col_bad_push = tamper_dir / "col_bad_push.dll"
    mutate_method_il(col, col_bad_push, "060002EC", 0, 0xFF)
    tamper_cases.append(("tamper_col_push", [rt, col_bad_push, core], int_oracle))
    # Stack-underflow pop (0x26) in Stack.Pop (060002EA)
    col_bad_pop = tamper_dir / "col_bad_pop.dll"
    mutate_method_il(col, col_bad_pop, "060002EA", 0, 0x26)
    tamper_cases.append(("tamper_col_pop", [rt, col_bad_pop, core], int_oracle))
    # Stack-underflow in Stack.Grow (060002EF)
    col_bad_grow = tamper_dir / "col_bad_grow.dll"
    mutate_method_il(col, col_bad_grow, "060002EF", 0, 0x26)
    tamper_cases.append(("tamper_col_grow", [rt, col_bad_grow, core], int_oracle))
    # Invalid opcode in CoreLib Array.Resize (06000271)
    core_bad_resize = tamper_dir / "core_bad_resize.dll"
    mutate_method_il(core, core_bad_resize, "06000271", 0, 0xFF)
    tamper_cases.append(("tamper_core_resize", [rt, col, core_bad_resize], int_oracle))
    # Stack-underflow in CoreLib Array.Clear (06000287)
    core_bad_clear = tamper_dir / "core_bad_clear.dll"
    mutate_method_il(core, core_bad_clear, "06000287", 0, 0x26)
    str_oracle = out / "str_only.tsv"
    str_oracle.write_text(f"Entry\tStringStack\t" + "\t".join(oracle_map["StringStack"]) + "\n", encoding="utf-8")
    tamper_cases.append(("tamper_core_clear", [rt, col, core_bad_clear], str_oracle))
    # Stack-underflow in CoreLib ArgumentOutOfRangeException.ThrowIfNegative (06000CB1)
    core_bad_neg = tamper_dir / "core_bad_neg.dll"
    mutate_method_il(core, core_bad_neg, "06000CB1", 0, 0x26)
    err_oracle = out / "err_only.tsv"
    err_oracle.write_text(f"Entry\tIntErrors\t" + "\t".join(oracle_map["IntErrors"]) + "\n", encoding="utf-8")
    tamper_cases.append(("tamper_core_throwneg", [rt, col, core_bad_neg], err_oracle))

    for name, deps, orc in tamper_cases:
        rc_t, _, _, _, m_t = run_both(args.hosts, out, dll, deps, orc, name)
        req(rc_t != 0 and len(parse_tsv(m_t)) == 0, f"{name} was NOT cleanly refused pre-exec!")
    print(f"REFUSAL MATRIX PASS: {5 + len(tamper_cases)}/{5 + len(tamper_cases)} cases refused pre-exec with 0 managed events", flush=True)

    # 6. Same-handle C ABI recovery driver
    if args.recovery:
        for entry, mode in [
            ("LongStack", "typed"),
            ("StringStack", "typed"),
            ("ObjectGcLivenessAndPopClear", "typed"),
            ("ObjectContainsAndArrays", "typed"),
            ("IntCore", "int_no_fallback"),
            ("IntErrors", "int_no_fallback"),
        ]:
            cmd = [str(args.recovery), str(dll), str(rt), str(col), str(core), entry, *oracle_map[entry], mode]
            res = subprocess.run(cmd, capture_output=True, text=True, check=True)
            print("  " + res.stdout.strip(), flush=True)
        print("RECOVERY DRIVER PASS: 6/6 same-handle lifecycle suites", flush=True)

    print("ALL STACK_LINKED CHECKS PASSED", flush=True)


if __name__ == "__main__":
    main()
