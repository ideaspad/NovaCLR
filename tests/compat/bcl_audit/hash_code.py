"""Audit System.HashCode public APIs executing via original .NET 10.0.14 CoreLib IL.

python -B tests/compat/bcl_audit/hash_code.py --hosts HOSTS --runtime FX --out NEW
Verifies:
- Dual-host parity (priority_plain == bcl_audit_host byte-identical) vs .NET 10.0.14
  Tier 1 & Tier 0 oracle across all 9 deterministic entrypoints (45 rows) in both
  forward and reverse dependency load orders.
- Strict unmodified linked_events.parse_events() validation across all CoreLib frames,
  nested IL helpers, lazy .cctor field initializations (HashCode.s_seed & Marvin.DefaultSeed),
  BCryptGenRandom / SR.GetResourceString / Unsafe / RuntimeHelpers / Enum services,
  0x7A NotSupportedException throws, and user GetHashCode callbacks.
- Refusals (status=5, 0 trace, 0 frames): bare-load, missing CoreLib, missing
  System.Runtime, duplicate CoreLib, tampered CoreLib (5 distinct IL mutations on
  Combine, Add, AddBytes, ToHashCode, .cctor), and struct without GetHashCode override.
"""
import argparse
from collections import Counter
import csv
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve()
ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests/compat/bcl_audit"))
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))

from external_cases import build
from joint_pe import Image
from linked_events import LinkedEvent, LinkedFrame, parse_events
from migration import require

CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
RUNTIME_SHA = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
INPUTS = (0, 1, -1, -2147483648, 2147483647)
METHODS = (
    "InstanceAddPrimitives",
    "InstanceAddStringsAndNulls",
    "InstanceAddEnumsAndNullables",
    "CombineAllEightArities",
    "AddBytesHeapAndStackalloc",
    "UserStructAndClassOverrides",
    "NotSupportedAndExceptions",
    "GcRootingAcrossCollect",
    "BoxUnboxAndRefHelper",
    "SeedDeterminismAcrossCalls",
)

BAD_STRUCT_CS = """using System;
public struct NoOverrideStruct { public int A; public int B; }
public static class Entry
{
    public static int BadStruct(int x)
    {
        return HashCode.Combine(new NoOverrideStruct { A = x, B = x + 1 });
    }
}
"""


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run_oracle(dll: Path, work: Path, tier0: bool) -> dict[tuple[str, int], int]:
    runner_dir = work / ("oracle_t0" if tier0 else "oracle_t1")
    runner_dir.mkdir(parents=True, exist_ok=True)
    csproj = runner_dir / "Oracle.csproj"
    csproj.write_text(
        "<Project Sdk=\"Microsoft.NET.Sdk\">\n"
        "  <PropertyGroup>\n"
        "    <OutputType>Exe</OutputType>\n"
        "    <TargetFramework>net10.0</TargetFramework>\n"
        "  </PropertyGroup>\n"
        f"  <ItemGroup><Reference Include=\"{dll}\" /></ItemGroup>\n"
        "</Project>\n",
        encoding="utf-8",
    )
    lines = [
        "using System;",
        "int[] xs = { 0, 1, -1, -2147483648, 2147483647 };",
    ]
    for m in METHODS:
        lines.append(f"foreach (var x in xs) Console.WriteLine(\"{m}\\t\" + x + \"\\t\" + Entry.{m}(x));")
    (runner_dir / "Program.cs").write_text("\n".join(lines) + "\n", encoding="utf-8")
    env = dict(**__import__("os").environ)
    if tier0:
        env["DOTNET_TieredCompilation"] = "0"
        env["DOTNET_ReadyToRun"] = "0"
    p = subprocess.run(["dotnet", "run", "--project", str(csproj)], env=env,
                       capture_output=True, text=True, check=True)
    out = {}
    for line in p.stdout.strip().splitlines():
        m, x, r = line.split("\t")
        out[(m, int(x))] = int(r)
    require(len(out) == len(METHODS) * len(INPUTS), "incomplete oracle output")
    return out


def write_cases_tsv(path: Path, expected: dict[tuple[str, int], int], methods=METHODS):
    with path.open("w", encoding="utf-8", newline="") as f:
        for m in methods:
            vals = [str(expected[(m, x)]) for x in INPUTS]
            f.write("\t".join(("Entry", m, *vals)) + "\n")


def run_host(exe: Path, deps: list[Path], dll: Path, cases: Path,
             trace_out: Path | None = None, audit_out: Path | None = None):
    cmd = [str(exe)]
    for d in deps:
        cmd += ["--load", str(d)]
    cmd += [str(dll), str(cases)]
    if trace_out is not None:
        cmd.append(str(trace_out))
    if audit_out is not None:
        cmd.append(str(audit_out))
    return subprocess.run(cmd, capture_output=True, text=True)


def parse_raw_tsv(path: Path):
    rows = []
    if not path.exists():
        return rows
    with path.open("r", encoding="utf-8", newline="") as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            rows.append(line.split("\t"))
    return rows


def build_virtual_calls(core: Image):
    """Independently verify constrained. !!k / !0 callvirt 060006F3 sites in CoreLib."""
    virtual = set()
    obj_hash = "060006F3"
    require(core.method(obj_hash).full_name == "System.Object::GetHashCode", "wrong Object::GetHashCode token")

    # All CoreLib targets reachable via constrained. callvirt Object::GetHashCode
    target_names = {
        "System.Boolean::GetHashCode",
        "System.Char::GetHashCode",
        "System.SByte::GetHashCode",
        "System.Byte::GetHashCode",
        "System.Int16::GetHashCode",
        "System.UInt16::GetHashCode",
        "System.Int32::GetHashCode",
        "System.UInt32::GetHashCode",
        "System.Int64::GetHashCode",
        "System.UInt64::GetHashCode",
        "System.Single::GetHashCode",
        "System.Double::GetHashCode",
        "System.IntPtr::GetHashCode",
        "System.UIntPtr::GetHashCode",
        "System.String::GetHashCode",
        "System.Enum::GetHashCode",
        "System.Nullable`1::GetHashCode",
        "System.HashCode::GetHashCode",
    }
    targets = []
    for rid in range(1, core.counts[6] + 1):
        tok = f"06{rid:06X}"
        m = core.method(tok)
        if m.full_name in target_names and m.signature.hex() == "200008" and m.ordinary_il():
            targets.append((tok, m.full_name))
    require(len(targets) == len(target_names), f"missing CoreLib GetHashCode overrides: got {len(targets)}")

    # Scan Combine<T1..T8>, Add<T>, and Nullable`1::GetHashCode for constrained. callvirt 060006F3
    callers = []
    for rid in range(1, core.counts[6] + 1):
        tok = f"06{rid:06X}"
        m = core.method(tok)
        if m.full_name in ("System.HashCode::Combine", "System.HashCode::Add", "System.Nullable`1::GetHashCode"):
            if m.ordinary_il():
                callers.append((tok, m))
    for caller_tok, m in callers:
        il = m.code
        for pos in range(len(il) - 10):
            if il[pos:pos + 2] == b"\xfe\x16" and il[pos + 6] == 0x6F:
                op = int.from_bytes(il[pos + 7:pos + 11], "little")
                if f"{op:08X}" == obj_hash:
                    site = f"IL_{pos:04X}"
                    core.site(caller_tok, site, obj_hash)
                    for t_tok, t_name in targets:
                        virtual.add((CORE_SHA, caller_tok, site, obj_hash, CORE_SHA, t_tok, t_name))

    # Also PE-verify standard CoreLib RuntimeHelpers.CreateSpan / GetSpanDataFrom virtual calls
    # reached by string formatting ("holder-" + ..., "boom:" + ...) in test fixtures.
    for caller_tok, site, operand, target_tok in (
        ("060080FA", "IL_001C", "060007C3", "060007C5"),
        ("0600812F", "IL_000B", "06000B0D", "060008C0"),
        ("06008170", "IL_000A", "06000B0D", "060008C0"),
    ):
        core.site(caller_tok, site, operand)
        t_method = core.method(target_tok)
        require(t_method.ordinary_il(), f"expected ordinary IL for {target_tok}")
        virtual.add((CORE_SHA, caller_tok, site, operand, CORE_SHA, target_tok, t_method.full_name))
    return virtual


def audit_stream(audit_log: Path, core: Image, client: Image, app_sha: str):
    rows = []
    with audit_log.open("r", encoding="utf-8", newline="") as f:
        for row in csv.reader(f, delimiter="\t"):
            if row:
                rows.append(row)
    require(len(rows) > 0, "empty audit log")
    virtual_calls = build_virtual_calls(core)
    roots = list(parse_events(rows, virtual_calls=virtual_calls))
    require(len(roots) > 0, "no parsed roots")

    entered_methods = Counter()
    services = Counter()
    callbacks = Counter()
    throws = Counter()
    cctor_fields = Counter()
    total_enters = 0
    total_returns = 0
    total_unwinds = 0

    for root in roots:
        if not isinstance(root, LinkedFrame):
            continue
        for ev in root.events():
            _, src, caller, il, operand, tgt, tok, name = ev.row
            if ev.event == "enter":
                total_enters += 1
                if tgt == CORE_SHA:
                    entered_methods[name] += 1
                if operand.startswith("04"):
                    cctor_fields[(operand, name)] += 1
            elif ev.event == "return":
                total_returns += 1
            elif ev.event == "unwind":
                total_unwinds += 1
            elif ev.event == "service":
                services[name] += 1
            elif ev.event == "callback":
                callbacks[name] += 1
            elif ev.event == "throw":
                throws[(name, il)] += 1

    require(total_enters == total_returns + total_unwinds,
            f"unbalanced frames: enter={total_enters} ret={total_returns} unwind={total_unwinds}")

    # Verify all required CoreLib System.HashCode and callee methods actually executed
    required_methods = (
        "System.HashCode::.cctor",
        "System.HashCode::GenerateGlobalSeed",
        "System.HashCode::Add",
        "System.HashCode::AddBytes",
        "System.HashCode::ToHashCode",
        "System.HashCode::Combine",
        "System.HashCode::Initialize",
        "System.HashCode::Round",
        "System.HashCode::QueueRound",
        "System.HashCode::MixState",
        "System.HashCode::MixEmptyState",
        "System.HashCode::MixFinal",
        "System.HashCode::GetHashCode",
        "System.HashCode::Equals",
        "System.Numerics.BitOperations::RotateLeft",
        "Interop::GetRandomBytes",
        "System.SR::get_HashCode_HashCodeNotSupported",
        "System.SR::get_HashCode_EqualityNotSupported",
        "System.String::GetHashCode",
        "System.Marvin::.cctor",
        "System.Marvin::GenerateSeed",
        "System.Marvin::get_DefaultSeed",
        "System.Marvin::ComputeHash32",
        "System.Marvin::Block",
        "System.Enum::GetHashCode",
        "System.Nullable`1::GetHashCode",
        "System.Single::GetHashCode",
        "System.Double::GetHashCode",
        "System.Object::GetHashCode",
        "System.Runtime.InteropServices.MemoryMarshal::GetReference",
        "System.ReadOnlySpan`1::get_Length",
    )
    for name in required_methods:
        require(entered_methods[name] > 0, f"CoreLib method never entered: {name}")

    # Verify all 8 Combine arities entered (by token)
    combine_tokens = set()
    for root in roots:
        if isinstance(root, LinkedFrame):
            for ev in root.events():
                if ev.event == "enter" and ev.row[7] == "System.HashCode::Combine":
                    combine_tokens.add(ev.row[6])
    require(len(combine_tokens) == 8, f"expected all 8 Combine<T1..T8> tokens, got {sorted(combine_tokens)}")

    # Verify required services executed
    for svc in (
        "Interop+BCrypt::BCryptGenRandom",
        "System.SR::GetResourceString",
        "System.Runtime.CompilerServices.RuntimeHelpers::GetHashCode",
        "System.Runtime.CompilerServices.RuntimeHelpers::GetRawData",
        "System.Enum::InternalGetCorElementType",
        "System.Runtime.CompilerServices.Unsafe::Add",
        "System.Runtime.CompilerServices.Unsafe::ReadUnaligned",
        "System.Runtime.CompilerServices.Unsafe::ByteOffset",
        "System.Runtime.CompilerServices.Unsafe::Subtract",
        "System.Runtime.CompilerServices.Unsafe::IsAddressLessThan",
        "System.Runtime.CompilerServices.Unsafe::BitCast",
    ):
        require(services[svc] > 0, f"CoreLib service never observed: {svc}")

    # Verify user callbacks executed
    for cb in (
        "CustomPoint::GetHashCode",
        "RefHolder::GetHashCode",
        "BaseItem::GetHashCode",
        "DerivedItem::GetHashCode",
        "ThrowingStruct::GetHashCode",
        "GcTriggerStruct::GetHashCode",
    ):
        require(callbacks[cb] > 0, f"user GetHashCode callback never observed: {cb}")

    # Verify lazy .cctor ran on ldsfld
    require(any(n == "System.HashCode::.cctor" for _, n in cctor_fields), "HashCode..cctor field init missing")
    require(any(n == "System.Marvin::.cctor" for _, n in cctor_fields), "Marvin..cctor field init missing")
    require(throws[("System.HashCode::GetHashCode", "IL_000A")] > 0, "HashCode::GetHashCode throw missing")
    require(throws[("System.HashCode::Equals", "IL_000A")] > 0, "HashCode::Equals throw missing")

    return {
        "rows": len(rows),
        "roots": len(roots),
        "enters": total_enters,
        "returns": total_returns,
        "unwinds": total_unwinds,
        "unique_core_methods": len(entered_methods),
        "combine_arities": len(combine_tokens),
        "services": sum(services.values()),
        "callbacks": sum(callbacks.values()),
        "throws": sum(throws.values()),
    }


def mutate_corelib_method(core_src: Path, core_img: Image, dest: Path, token: str):
    data = bytearray(core_src.read_bytes())
    rid = int(token[2:], 16)
    rva = core_img.row(6, rid)[0]
    pos = core_img.offset(rva)
    head = data[pos]
    start = pos + 1 if (head & 3) == 2 else pos + 4 * (int.from_bytes(data[pos:pos + 2], "little") >> 12)
    data[start] ^= 0xFF
    dest.write_bytes(data)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--hosts", type=Path, required=True)
    ap.add_argument("--runtime", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--source", type=Path, default=Path(__file__).with_name("HashCodeCases.cs.in"))
    args = ap.parse_args()

    out = args.out
    require(not out.exists(), f"output directory already exists: {out}")
    out.mkdir(parents=True)

    core_dll = args.runtime / "System.Private.CoreLib.dll"
    runtime_dll = args.runtime / "System.Runtime.dll"
    require(sha256(core_dll) == CORE_SHA, "unexpected CoreLib sha256")
    require(sha256(runtime_dll) == RUNTIME_SHA, "unexpected System.Runtime sha256")

    plain_exe = args.hosts / "priority_plain.exe"
    audit_exe = args.hosts / "bcl_audit_host.exe"
    require(plain_exe.exists() and audit_exe.exists(), "missing host executables")

    # 1. Build HashCodeCases.dll & run .NET 10.0.14 Tier 1 + Tier 0 oracles
    code_text = args.source.read_text(encoding="utf-8")
    dll = build(out / "build", "HashCodeCases", code_text, "<Nullable>enable</Nullable></PropertyGroup>")
    app_sha = sha256(dll)

    t1 = run_oracle(dll, out, tier0=False)
    t0 = run_oracle(dll, out, tier0=True)
    require(t1 == t0, "Tier 1 != Tier 0 oracle mismatch")

    cases_tsv = out / "cases.tsv"
    write_cases_tsv(cases_tsv, t1)

    core_img = Image(core_dll, CORE_SHA)
    client_img = Image(dll, app_sha)

    # 2. Forward & reverse dependency load orders on BOTH hosts
    for order_name, deps in (
        ("forward", [core_dll, runtime_dll]),
        ("reverse", [runtime_dll, core_dll]),
    ):
        audit_log = out / f"{order_name}_managed.tsv"
        trace_log = out / f"{order_name}_trace.tsv"

        p1 = run_host(plain_exe, deps, dll, cases_tsv)
        require(p1.returncode == 0, f"{order_name} plain failed:\n{p1.stdout}\n{p1.stderr}")
        p2 = run_host(audit_exe, deps, dll, cases_tsv, trace_log, audit_log)
        require(p2.returncode == 0, f"{order_name} audit failed:\n{p2.stdout}\n{p2.stderr}")
        require(p1.stdout == p2.stdout and p1.stderr == p2.stderr,
                f"{order_name} dual-host stdout/stderr mismatch")

        stats = audit_stream(audit_log, core_img, client_img, app_sha)
        print(f"PASS {order_name}: methods={len(METHODS)} rows={len(METHODS)*len(INPUTS)} "
              f"dual_host=byte_exact audit={stats}")

    # 3. Refusals: bare-load, missing CoreLib, missing System.Runtime, duplicate CoreLib,
    #    5 CoreLib IL mutations, and struct without GetHashCode override
    refusal_cases = out / "refusal_cases.tsv"
    write_cases_tsv(refusal_cases, t1, methods=("CombineAllEightArities", "AddBytesHeapAndStackalloc"))

    def check_refusal(label: str, deps: list[Path], target_dll: Path, target_cases: Path):
        alog = out / f"refuse_{label}_managed.tsv"
        tlog = out / f"refuse_{label}_trace.tsv"
        p = run_host(audit_exe, deps, target_dll, target_cases, tlog, alog)
        combined = p.stdout + "\n" + p.stderr
        require(p.returncode != 0, f"refusal {label} unexpectedly succeeded")
        require("status=5" in combined, f"refusal {label} did not report status=5: {combined}")
        require(not alog.exists() or alog.stat().st_size == 0, f"refusal {label} emitted audit frames")
        require(not tlog.exists() or tlog.stat().st_size == 0, f"refusal {label} emitted trace events")
        print(f"REFUSE_PASS {label}: status=5 frames=0 trace=0")

    check_refusal("bare_load", [], dll, refusal_cases)
    check_refusal("missing_corelib", [runtime_dll], dll, refusal_cases)
    check_refusal("missing_runtime", [core_dll], dll, refusal_cases)
    core_dup = out / "CoreLibDup.dll"
    shutil.copyfile(core_dll, core_dup)
    check_refusal("duplicate_corelib", [core_dll, core_dup, runtime_dll], dll, refusal_cases)

    # 5 tampered CoreLib IL mutations (Combine, Add, AddBytes, ToHashCode, .cctor)
    for label, tok in (
        ("tamper_combine", "06001574"),
        ("tamper_add", "06001582"),
        ("tamper_addbytes", "06001584"),
        ("tamper_tohashcode", "06001586"),
        ("tamper_cctor", "06001589"),
    ):
        bad_core = out / f"{label}_core.dll"
        mutate_corelib_method(core_dll, core_img, bad_core, tok)
        check_refusal(label, [bad_core, runtime_dll], dll, refusal_cases)

    # Struct without GetHashCode override
    bad_dll = build(out / "build_bad", "BadStruct", BAD_STRUCT_CS, "<Nullable>enable</Nullable></PropertyGroup>")
    bad_cases = out / "bad_cases.tsv"
    bad_cases.write_text("Entry\tBadStruct\t0\t0\t0\t0\t0\n", encoding="utf-8")
    check_refusal("struct_no_override", [core_dll, runtime_dll], bad_dll, bad_cases)

    # Restored run after all refusals
    pr = run_host(plain_exe, [core_dll, runtime_dll], dll, cases_tsv)
    require(pr.returncode == 0 and "methods=10 rows=50 exceptions=0" in pr.stdout,
            f"restored run failed: {pr.stdout}\n{pr.stderr}")
    print(f"HASH_CODE_AUDIT_PASS dll_sha256={app_sha} refusals=10 restored=exact")


if __name__ == "__main__":
    main()
