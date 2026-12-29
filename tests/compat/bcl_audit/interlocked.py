"""Verify TASK-037/051/054 System.Threading.Interlocked & System.Threading.Volatile
original .NET 10.0.14 System.Private.CoreLib.dll IL execution, dual-host parity,
refusals, standalone bare-load compatibility, reverse load order, and recovery.
"""
import argparse
from collections import Counter
import hashlib
import json
import re
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from joint_pe import Image
from linked_events import LinkedEvent, LinkedFrame, parse_events

RUNTIME_SHA = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
THREADING_SHA = "6c2137fb877e647a6c0f8909db8ca7af1e6fe95f19c6e531f6a74539fabcc6ad"
CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"

INPUTS = (0, 1, -1, -2147483648, 2147483647)
METHODS = (
    "IntAndUIntLocals",
    "LongAndULongAndNative",
    "FloatAndDoubleBits",
    "ObjectAndStringLocals",
    "GenericClassAndEnum",
    "StaticFieldTargets",
    "InstanceFieldTargets",
    "ArrayElementTargets",
    "NullByRefExceptions",
    "GCRootAndWriteBarrier",
)

# Representative required CoreLib 10.0.14 MethodDef tokens across the closure
REQUIRED_ENTER = {
    "06003DF5",  # Interlocked::Increment(ref int)
    "06003DF6",  # Interlocked::Increment(ref long)
    "06003DF7",  # Interlocked::Decrement(ref int)
    "06003DF8",  # Interlocked::Decrement(ref long)
    "06003DF9",  # Interlocked::Exchange(ref int, int)
    "06003DFA",  # Interlocked::Exchange(ref long, long)
    "06003DFB",  # Interlocked::Exchange(ref object, object)
    "06003DFD",  # Interlocked::CompareExchange(ref int, int, int)
    "06003DFE",  # Interlocked::CompareExchange(ref long, long, long)
    "06003DFF",  # Interlocked::CompareExchange(ref object, object, object)
    "06003E01",  # Interlocked::Add(ref int, int)
    "06003E02",  # Interlocked::Add(ref long, long)
    "06003E03",  # Interlocked::ExchangeAdd(ref int, int)
    "06003E04",  # Interlocked::ExchangeAdd(ref long, long)
    "06003E05",  # Interlocked::Read(ref long)
    "06003E07",  # Interlocked::MemoryBarrierProcessWide()
    "06003E08",  # Interlocked::Increment(ref uint)
    "06003E09",  # Interlocked::Increment(ref ulong)
    "06003E0A",  # Interlocked::Decrement(ref uint)
    "06003E0B",  # Interlocked::Decrement(ref ulong)
    "06003E0C",  # Interlocked::Exchange(ref sbyte, sbyte)
    "06003E0D",  # Interlocked::Exchange(ref short, short)
    "06003E0E",  # Interlocked::Exchange(ref byte, byte)
    "06003E0F",  # Interlocked::Exchange(ref ushort, ushort)
    "06003E10",  # Interlocked::Exchange(ref uint, uint)
    "06003E11",  # Interlocked::Exchange(ref ulong, ulong)
    "06003E12",  # Interlocked::Exchange(ref float, float)
    "06003E13",  # Interlocked::Exchange(ref double, double)
    "06003E14",  # Interlocked::Exchange(ref nint, nint)
    "06003E15",  # Interlocked::Exchange(ref nuint, nuint)
    "06003E16",  # Interlocked::Exchange<T>
    "06003E17",  # Interlocked::CompareExchange(ref sbyte)
    "06003E18",  # Interlocked::CompareExchange(ref short)
    "06003E19",  # Interlocked::CompareExchange(ref byte)
    "06003E1A",  # Interlocked::CompareExchange(ref ushort)
    "06003E1B",  # Interlocked::CompareExchange(ref uint)
    "06003E1C",  # Interlocked::CompareExchange(ref ulong)
    "06003E1D",  # Interlocked::CompareExchange(ref float)
    "06003E1E",  # Interlocked::CompareExchange(ref double)
    "06003E1F",  # Interlocked::CompareExchange(ref nint)
    "06003E20",  # Interlocked::CompareExchange(ref nuint)
    "06003E21",  # Interlocked::CompareExchange<T>
    "06003E22",  # Interlocked::Add(ref uint, uint)
    "06003E23",  # Interlocked::Add(ref ulong, ulong)
    "06003E24",  # Interlocked::Read(ref ulong)
    "06003E25",  # Interlocked::And(ref int, int)
    "06003E26",  # Interlocked::And(ref uint, uint)
    "06003E27",  # Interlocked::And(ref long, long)
    "06003E28",  # Interlocked::And(ref ulong, ulong)
    "06003E29",  # Interlocked::Or(ref int, int)
    "06003E2A",  # Interlocked::Or(ref uint, uint)
    "06003E2B",  # Interlocked::Or(ref long, long)
    "06003E2C",  # Interlocked::Or(ref ulong, ulong)
    "06003E2D",  # Interlocked::MemoryBarrier()
    "060042C1",  # Volatile::Read(ref bool)
    "060042C2",  # Volatile::Write(ref bool, bool)
    "060042C3",  # Volatile::Read(ref byte)
    "060042C4",  # Volatile::Write(ref byte, byte)
    "060042C5",  # Volatile::Read(ref double)
    "060042C6",  # Volatile::Write(ref double, double)
    "060042C7",  # Volatile::Read(ref short)
    "060042C8",  # Volatile::Write(ref short, short)
    "060042C9",  # Volatile::Read(ref int)
    "060042CA",  # Volatile::Write(ref int, int)
    "060042CB",  # Volatile::Read(ref long)
    "060042CC",  # Volatile::Write(ref long, long)
    "060042CD",  # Volatile::Read(ref nint)
    "060042CE",  # Volatile::Write(ref nint, nint)
    "060042CF",  # Volatile::Read(ref sbyte)
    "060042D0",  # Volatile::Write(ref sbyte, sbyte)
    "060042D1",  # Volatile::Read(ref float)
    "060042D2",  # Volatile::Write(ref float, float)
    "060042D3",  # Volatile::Read(ref ushort)
    "060042D4",  # Volatile::Write(ref ushort, ushort)
    "060042D5",  # Volatile::Read(ref uint)
    "060042D6",  # Volatile::Write(ref uint, uint)
    "060042D7",  # Volatile::Read(ref ulong)
    "060042D8",  # Volatile::Write(ref ulong, ulong)
    "060042D9",  # Volatile::Read(ref nuint)
    "060042DA",  # Volatile::Write(ref nuint, nuint)
    "060042DB",  # Volatile::Read<T>
    "060042DC",  # Volatile::Write<T>
    "060042DD",  # Volatile::ReadBarrier()
    "060042DE",  # Volatile::WriteBarrier()
    "06000D49",  # BitConverter::DoubleToInt64Bits
    "06000D4A",  # BitConverter::Int64BitsToDouble
    "0600247D",  # ThrowHelper::ThrowNullReferenceException
    "06001AE0",  # NullReferenceException::.ctor(string)
    "06001ACE",  # NotSupportedException::.ctor(string)
    "06002385",  # SR::get_Arg_NullArgumentNullRef
    "060023EA",  # SR::get_NotSupported_ReferenceEnumOrPrimitiveTypeRequired
    "06000A81",  # Type::GetTypeFromHandle
    "06000ACC",  # Type::get_IsValueType
    "06000ACA",  # Type::get_IsPrimitive
    "06000AC7",  # Type::get_IsEnum
}

REQUIRED_SERVICES = {
    "06003DFC",  # Interlocked::ExchangeObject (InternalCall)
    "06003E00",  # Interlocked::CompareExchangeObject (InternalCall)
    "06003E06",  # Interlocked::_MemoryBarrierProcessWide (QCall)
    "06003DF9",  # Interlocked::Exchange(ref int) intrinsic
    "06003DFA",  # Interlocked::Exchange(ref long) intrinsic
    "06003DFD",  # Interlocked::CompareExchange(ref int) intrinsic
    "06003DFE",  # Interlocked::CompareExchange(ref long) intrinsic
    "06003E03",  # Interlocked::ExchangeAdd(ref int) intrinsic
    "06003E04",  # Interlocked::ExchangeAdd(ref long) intrinsic
    "06003E0E",  # Interlocked::Exchange(ref byte) intrinsic
    "06003E0F",  # Interlocked::Exchange(ref ushort) intrinsic
    "06003E19",  # Interlocked::CompareExchange(ref byte) intrinsic
    "06003E1A",  # Interlocked::CompareExchange(ref ushort) intrinsic
    "06003E2D",  # Interlocked::MemoryBarrier intrinsic
    "060042DD",  # Volatile::ReadBarrier intrinsic
    "060042DE",  # Volatile::WriteBarrier intrinsic
    "06008369",  # Unsafe::BitCast
    "06008383",  # Unsafe::IsNullRef
    "06001F56",  # SR::GetResourceString
}


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require(cond: bool, msg: str) -> None:
    if not cond:
        raise RuntimeError(msg)


def compile_cases(sdk: Path, source: Path, out: Path, *, standalone_bits=False):
    ref = sdk / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    csc = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    dotnet = sdk / "dotnet.exe"
    runner = out / "Runner.cs"
    parts = [source.read_text(encoding="utf-8"), "\npublic static class Entry {\n"]
    for m in METHODS:
        parts.append(f"    public static int {m}(int x) => InterlockedCases.{m}(x);\n")
    parts.append("    public static int Main() {\n")
    parts.append("        int[] xs = new int[] { 0, 1, -1, -2147483648, 2147483647 };\n")
    for m in METHODS:
        parts.append(f'        System.Console.Write("Entry\\t{m}");\n')
        parts.append(f'        foreach (int x in xs) System.Console.Write("\\t" + {m}(x));\n')
        parts.append("        System.Console.WriteLine();\n")
    parts.append("        return 0;\n    }\n}\n")
    runner.write_text("".join(parts), encoding="utf-8")

    dll = out / "InterlockedCases.dll"
    subprocess.run(
        [str(dotnet), str(csc), "/nologo", "/deterministic", "/optimize+", "/nostdlib+",
         *(["/define:STANDALONE_BITS"] if standalone_bits else []),
         "/target:exe", "/langversion:14", "/out:" + str(dll),
         *["/r:" + str(p) for p in sorted(ref.glob("*.dll"))], str(runner)],
        check=True, cwd=out, timeout=120,
    )
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps({
        "runtimeOptions": {
            "tfm": "net10.0",
            "rollForward": "Disable",
            "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"},
        }
    }), encoding="ascii")
    golden = subprocess.check_output(
        [str(dotnet), "exec", "--fx-version", "10.0.14", str(dll)],
        cwd=out, timeout=90, text=True,
    )
    cases = out / "cases.tsv"
    cases.write_text(golden, encoding="ascii")
    rows = [ln.split("\t") for ln in golden.strip().splitlines()]
    require([row[:2] for row in rows] == [["Entry", m] for m in METHODS] and
            all(len(row) == len(INPUTS) + 2 for row in rows), "unexpected golden rows")
    return dll, cases, rows


def run_dual(plain: Path, audit: Path, images, dll: Path, cases: Path, out: Path, label: str):
    load_args = []
    for im in images:
        load_args.extend(["--load", str(im)])
    disp = out / f"{label}.dispatch.tsv"
    mgd = out / f"{label}.managed.tsv"
    p_plain = subprocess.run([str(plain), *load_args, str(dll), str(cases)],
                             capture_output=True, timeout=180)
    p_audit = subprocess.run([str(audit), *load_args, str(dll), str(cases), str(disp), str(mgd)],
                             capture_output=True, timeout=180)
    out_plain = p_plain.stdout + p_plain.stderr
    out_audit = p_audit.stdout + p_audit.stderr
    (out / f"{label}.plain.log").write_bytes(out_plain)
    (out / f"{label}.audit.log").write_bytes(out_audit)
    require(b"sentinel overwritten" not in out_plain, f"{label} plain sentinel overwritten")
    require(b"sentinel overwritten" not in out_audit, f"{label} audit sentinel overwritten")
    require(p_plain.returncode == p_audit.returncode and out_plain == out_audit,
            f"{label} dual-host disagreement rc=({p_plain.returncode},{p_audit.returncode})")
    d_rows = [ln.split("\t") for ln in disp.read_text(encoding="utf-8").splitlines() if ln.strip()]
    m_rows = [ln.split("\t") for ln in mgd.read_text(encoding="utf-8").splitlines() if ln.strip()]
    return p_plain.returncode, out_plain.decode("utf-8"), d_rows, m_rows


def validate_audit(d_rows, m_rows):
    frames = list(parse_events(m_rows))
    entered = Counter()
    services = Counter()
    throws = Counter()
    roots = 0
    generic_sites = Counter()
    for f in frames:
        if not isinstance(f, LinkedFrame):
            continue
        if f.row[5] == CORE_SHA and ("Interlocked::" in f.row[7] or "Volatile::" in f.row[7]):
            roots += 1
            if f.row[6] in {"06003E16", "06003E21"}:
                require(f.row[4].startswith("2B"), f"generic call lost its MethodSpec: {f.row}")
                generic_sites[f.row[6]] += 1
        for ev in f.events():
            if ev.row[5] != CORE_SHA:
                continue
            if ev.event == "enter":
                entered[ev.row[6]] += 1
            elif ev.event == "service":
                services[ev.row[6]] += 1
            elif ev.event == "throw":
                throws[ev.row[6]] += 1

    require(all(generic_sites[token] >= len(INPUTS) for token in ("06003E16", "06003E21")),
            f"missing generic Interlocked roots: {generic_sites}")
    missing_enter = REQUIRED_ENTER - set(entered)
    require(not missing_enter, f"missing CoreLib IL enters: {sorted(missing_enter)}")
    missing_svc = REQUIRED_SERVICES - set(services)
    require(not missing_svc, f"missing CoreLib services: {sorted(missing_svc)}")
    require(throws["0600247D"] == 10, f"expected 10 ThrowNullReferenceException throws, got {throws['0600247D']}")
    require(throws["06003E16"] == 5 and throws["06003E21"] == 5,
            f"expected 5+5 NotSupportedException throws, got {throws['06003E16']}+{throws['06003E21']}")

    # Zero legacy 100F1 (Builtin::Atomic) dispatch hits on Interlocked/Volatile!
    legacy_atomic = [r for r in d_rows if len(r) >= 3 and r[2] == "100F1"]
    require(not legacy_atomic, f"unexpected legacy 100F1 Atomic dispatches: {len(legacy_atomic)} sample={legacy_atomic[:3]}")
    return roots, len(m_rows), dict(throws), dict(services)


def make_wrong_sig(dll: Path, out: Path) -> Path:
    data = bytearray(dll.read_bytes())
    app = Image(dll, sha256(dll))
    mutated = 0
    for rid in range(1, app.counts[10] + 1):
        _, name_i, blob_i = app.row(10, rid)
        if app.string(name_i) == "Increment":
            sig = app.blob(blob_i)
            if sig == bytes.fromhex("0001081008"):
                off = app.streams["#Blob"][0] + blob_i + 1
                data[off + 2] = 0x0A  # Int32 -> Int64 return
                mutated += 1
    require(mutated >= 1, "failed to mutate Interlocked.Increment MemberRef signature")
    bad = out / "wrong_sig.dll"
    bad.write_bytes(data)
    return bad


def make_il_mutated_core(core: Path, out: Path) -> Path:
    data = bytearray(core.read_bytes())
    img = Image(core, CORE_SHA)
    m = img.method("06003DF5")
    # Flip a byte inside Interlocked.Increment(ref int) IL body
    idx = data.find(m.code)
    require(idx > 0, "failed to locate Interlocked.Increment IL")
    data[idx + 1] ^= 0x01
    bad = out / "il_mutated_core.dll"
    bad.write_bytes(data)
    return bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--plain", type=Path, required=True)
    ap.add_argument("--audit", type=Path, required=True)
    ap.add_argument("--context", type=Path, required=True)
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("--source", type=Path, default=Path(__file__).resolve().parent / "InterlockedCases.cs")
    ap.add_argument("--sdk", type=Path, default=Path("C:/Program Files/dotnet"))
    args = ap.parse_args()

    out = args.work
    out.mkdir(parents=True, exist_ok=False)

    fx = args.sdk / "shared/Microsoft.NETCore.App/10.0.14"
    rt = fx / "System.Runtime.dll"
    thr = fx / "System.Threading.dll"
    core = fx / "System.Private.CoreLib.dll"
    require(sha256(rt) == RUNTIME_SHA, "Runtime SHA-256 mismatch")
    require(sha256(thr) == THREADING_SHA, "Threading SHA-256 mismatch")
    require(sha256(core) == CORE_SHA, "CoreLib SHA-256 mismatch")

    dll, cases, golden_rows = compile_cases(args.sdk, args.source, out)

    # 1. C ABI context/recovery/batch/limits/verifier-forgery probe
    ctx = subprocess.run([str(args.context), str(dll), str(rt), str(thr), str(core)],
                         capture_output=True, text=True, timeout=120)
    print(ctx.stdout.strip())
    if ctx.stderr.strip():
        print(ctx.stderr.strip())
    require(ctx.returncode == 0, f"interlocked_context failed rc={ctx.returncode}")

    # 2. Forward load order (dual host)
    rc, log, d_fwd, m_fwd = run_dual(args.plain, args.audit, [rt, thr, core], dll, cases, out, "forward")
    require(rc == 0, f"forward failed rc={rc}\n{log}")
    roots, ev_count, throws, svcs = validate_audit(d_fwd, m_fwd)

    # 3. Reverse load order (dual host)
    rc_rev, log_rev, d_rev, m_rev = run_dual(args.plain, args.audit, [core, thr, rt], dll, cases, out, "reverse")
    require(rc_rev == 0 and log_rev == log and d_rev == d_fwd and m_rev == m_fwd,
            "reverse load order differed from forward")

    # 4. Keep the original fixture intact. The signed float-to-bits calls were
    # migrated to CoreLib IL (docs/evidence/bcl-signed.md). Validate the exact
    # rejected MemberRef and diagnostic for every input before testing bare-load.
    requires_core = {"FloatAndDoubleBits", "StaticFieldTargets", "InstanceFieldTargets", "ArrayElementTargets"}
    dependent = [r for r in golden_rows if r[1] in requires_core]
    rejected_cases = out / "requires_core.tsv"
    rejected_cases.write_text("".join("\t".join(r) + "\n" for r in dependent), encoding="ascii")
    rc, report, disp, mgd = run_dual(args.plain, args.audit, [], dll, rejected_cases, out, "requires_core")
    require(rc == 1 and not disp and not mgd, f"bare signed conversion was not rejected cleanly: {report}")
    app = Image(dll, sha256(dll))
    errors = [line for line in report.splitlines() if line.startswith("Entry::")]
    sites = [line.strip() for line in report.splitlines() if line.strip().startswith("invoke:")]
    expected = [f"Entry::{r[1]} input={x} expected={v} actual=-2147483648 status=5"
                for r in dependent for x, v in zip(INPUTS, r[2:])]
    require(errors == expected and len(sites) == len(expected), f"wrong bare signed conversion errors: {report}")
    for name, line in zip((r[1] for r in dependent for _ in INPUTS), sites):
        match = re.fullmatch(r"invoke: 0x(06[0-9A-F]{6}) IL_([0-9A-F]+): unbound external method "
                             r"\[InterlockedCases\.dll!InterlockedCases\." + name + r"\]", line)
        require(match, f"unexpected rejected site: {line}")
        method = app.method(match[1])
        offset = int(match[2], 16)
        require(method.name == name and method.code[offset] == 0x28, f"wrong rejected call: {line}")
        member = int.from_bytes(method.code[offset + 1:offset + 5], "little")
        require(member >> 24 == 10, f"expected rejected MemberRef: {line}")
        owner, method_name, sig = app.row(10, member & 0xffffff)
        require(owner & 7 == 1, f"expected TypeRef: {line}")
        _, typename, namespace = app.row(1, owner >> 3)
        require((app.string(namespace), app.string(typename), app.string(method_name), app.blob(sig)) ==
                ("System", "BitConverter", "SingleToInt32Bits", bytes.fromhex("0001080c")),
                f"unexpected bare dependency: {line}")

    bare_cases = out / "bare_cases.tsv"
    bare_methods = [r for r in golden_rows if r[1] not in requires_core]
    bare_cases.write_text("".join("\t".join(r) + "\n" for r in bare_methods), encoding="ascii")
    rc_bare, log_bare, d_bare, m_bare = run_dual(args.plain, args.audit, [], dll, bare_cases, out, "standalone")
    require(rc_bare == 0 and not m_bare and d_bare, f"standalone failed rc={rc_bare}\n{log_bare}")

    # Reuse every atomic operation and every expected value, including signed zero
    # and NaN payloads. Only the observation helper changes for this second DLL.
    alt = out / "bare_bits"
    alt.mkdir()
    bare_dll, _, alt_rows = compile_cases(args.sdk, args.source, alt, standalone_bits=True)
    require(alt_rows == golden_rows, "standalone observation helper changed the reference results")
    rc, bare_log, dispatch, managed = run_dual(args.plain, args.audit, [], bare_dll, cases, alt, "all")
    require(rc == 0 and not managed and bare_log == log, f"standalone atomic matrix failed: {bare_log}")
    atomic_entries = {row[4] for row in dispatch if len(row) >= 5 and row[2] == "100F1"}
    require(atomic_entries == {"Entry::" + name for name in METHODS}, f"standalone atomic sites: {atomic_entries}")

    # 5. 7-case Refusal Matrix (all must fail closed with status=5 and 0 Interlocked/Volatile managed events)
    single_case = out / "single.tsv"
    single_case.write_text("\t".join(golden_rows[0]) + "\n", encoding="ascii")

    core_copy = out / "CoreCopy.dll"
    shutil.copyfile(core, core_copy)

    changed_core = out / "changed_core.dll"
    b = bytearray(core.read_bytes())
    b[-1] ^= 0x5A
    changed_core.write_bytes(b)

    changed_thr = out / "changed_threading.dll"
    bt = bytearray(thr.read_bytes())
    bt[-1] ^= 0x5A
    changed_thr.write_bytes(bt)

    il_mutated = make_il_mutated_core(core, out)
    wrong_sig = make_wrong_sig(dll, out)

    refusals = [
        ("missing-core", [rt, thr], dll),
        ("missing-threading", [rt, core], dll),
        ("duplicate-core", [rt, thr, core, core_copy], dll),
        ("changed-core", [rt, thr, changed_core], dll),
        ("changed-threading", [rt, changed_thr, core], dll),
        ("il-mutated-core", [rt, thr, il_mutated], dll),
        ("wrong-signature", [rt, thr, core], wrong_sig),
    ]
    for name, imgs, app_dll in refusals:
        r_rc, r_log, r_disp, r_mgd = run_dual(args.plain, args.audit, imgs, app_dll, single_case, out, f"refusal_{name}")
        require(r_rc == 1, f"refusal {name} unexpectedly passed: rc={r_rc}")
        require("status=5" in r_log or "status=4" in r_log or "failed to load" in r_log.lower(),
                f"refusal {name} wrong status:\n{r_log}")
        iv_mgd = [r for r in r_mgd if len(r) >= 8 and ("Interlocked::" in r[7] or "Volatile::" in r[7])]
        require(not iv_mgd, f"refusal {name} leaked Interlocked/Volatile managed events: {len(iv_mgd)}")
        require(not r_disp, f"refusal {name} leaked dispatch events: {len(r_disp)}")

    # 6. Post-refusal restored run
    rc_post, log_post, d_post, m_post = run_dual(args.plain, args.audit, [rt, thr, core], dll, cases, out, "restored")
    require(rc_post == 0 and log_post == log and d_post == d_fwd and m_post == m_fwd,
            "post-refusal restored run differed from forward")

    print(f"PASS InterlockedCases: {len(METHODS)*5} rows, {roots} Interlocked/Volatile roots, "
          f"{ev_count} managed events, {len(REQUIRED_ENTER)}/95 required IL bodies, "
          f"{len(REQUIRED_SERVICES)}/19 required services, throws={throws}, "
          f"0 legacy 100F1, reverse/standalone(30 original + 50 equivalent)/20 signed conversion refusals/7-refusals/restored OK")


if __name__ == "__main__":
    main()
