"""End-to-end verification & audit suite for System.Numerics.BigInteger linked IL (z815)."""
from collections import Counter
import argparse
import filecmp
import re
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
NOVA = HERE.parents[2]
sys.path.insert(0, str(NOVA / "tools/compat/bcl_audit"))

from external_cases import build
from decimal_cases import PROJECT
from joint_pe import Image


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require(cond: bool, msg: str):
    if not cond:
        raise AssertionError(msg)


def patch_assembly_version(src: Path, dst: Path, new_major: int):
    """Change only the Assembly MajorVersion, retaining the original file."""
    image = Image(src, sha256(src))
    try:
        require(image.version == "10.0.0.0", f"Unexpected identity of {src}")
        data = bytearray(image.data)
        struct.pack_into("<H", data, image.tables[32][0] + 4, new_major)
        dst.write_bytes(data)
    finally:
        image.close()


def patch_assemblyref_version(src: Path, dst: Path, asm_name: bytes, new_major: int):
    image = Image(src, sha256(src))
    try:
        refs = [rid for rid in range(1, image.counts[35] + 1)
                if image.string(image.row(35, rid)[6]) == asm_name.decode("ascii")]
        require(len(refs) == 1, f"Expected a unique {asm_name!r} reference")
        require(image.row(35, refs[0])[0] == 10, "Unexpected reference version")
        start, stride, _ = image.tables[35]
        data = bytearray(image.data)
        struct.pack_into("<H", data, start + (refs[0] - 1) * stride, new_major)
        dst.write_bytes(data)
    finally:
        image.close()


def patch_ascii_string(src: Path, dst: Path, old: bytes, new: bytes):
    require(len(old) == len(new), "replacement length mismatch")
    data = src.read_bytes()
    cnt = data.count(old)
    require(cnt >= 1, f"{old!r} not found in {src}")
    dst.write_bytes(data.replace(old, new, 1))


def audit_managed_events(caller_dll: Path, disp_path: Path, mg_path: Path):
    disp = [l.split("\t") for l in disp_path.read_text(encoding="utf-8").splitlines() if l.strip()]
    mg = (l.rstrip("\n").split("\t") for l in mg_path.open(encoding="utf-8") if l.strip())

    legacy_1011b = [r for r in disp if len(r) >= 3 and r[2].upper() == "1011B"]
    require(not legacy_1011b, f"Found {len(legacy_1011b)} legacy 1011B dispatches: {legacy_1011b[:3]}")
    linked_20000 = [r for r in disp if len(r) >= 3 and r[2].upper() in ("20000", "20001") and "BigInteger" in r[0]]
    require(len(linked_20000) >= 500, f"Expected >= 500 linked BigInteger roots, got {len(linked_20000)}")

    app_sha = sha256(caller_dll)
    num_sha = sha256(NUMERICS_DLL)
    core_sha = sha256(CORELIB_DLL)
    valid_shas = {app_sha, num_sha, core_sha}

    stack = []
    callee_counts = Counter()
    dst_shas = Counter()
    actions = Counter()
    for row in mg:
        require(len(row) == 9, f"Malformed managed.tsv row: {row}")
        entry, src_sha, caller, site, operand, dst_sha, callee, member, action = row
        require(src_sha in valid_shas and dst_sha in valid_shas, f"Unknown SHA in row: {row}")
        actions[action] += 1
        dst_shas[dst_sha] += 1
        if action == "enter":
            callee_counts[member] += 1
            stack.append(row[:-1])
        elif action in ("return", "unwind"):
            require(bool(stack), f"Unmatched {action}: {row}")
            top = stack.pop()
            require(top == row[:-1], f"Mismatched enter/{action}: {top} vs {row[:-1]}")
        elif action in ("service", "throw"):
            require(bool(stack), f"{action} outside active frame: {row}")
            if action == "throw":
                require(operand == "00000000", f"throw must have zero operand: {row}")
        else:
            raise AssertionError(f"Unknown action: {row}")
    require(not stack, f"Unclosed frames at end of managed.tsv: {stack[:3]}")

    # Verify real Numerics + CoreLib IL execution coverage
    require(callee_counts["System.Numerics.BigInteger::.cctor"] == 1,
            f"BigInteger..cctor must run once per context, got {callee_counts['System.Numerics.BigInteger::.cctor']}")
    require(callee_counts["System.HashCode::.cctor"] == 1,
            f"HashCode..cctor must run once per context, got {callee_counts['System.HashCode::.cctor']}")
    for required_member in (
        "System.Numerics.BigInteger::.ctor",
        "System.Numerics.BigInteger::op_Addition",
        "System.Numerics.BigInteger::op_Subtraction",
        "System.Numerics.BigInteger::op_Multiply",
        "System.Numerics.BigInteger::op_Division",
        "System.Numerics.BigInteger::op_Modulus",
        "System.Numerics.BigInteger::DivRem",
        "System.Numerics.BigInteger::Pow",
        "System.Numerics.BigInteger::GreatestCommonDivisor",
        "System.Numerics.BigInteger::GetHashCode",
        "System.Numerics.BigInteger::Equals",
        "System.Numerics.BigInteger::CompareTo",
        "System.Numerics.BigInteger::ToByteArray",
        "System.Numerics.BigInteger::TryWriteBytes",
        "System.Numerics.BigIntegerCalculator::<Multiply>g__MultiplyKaratsuba|64_0",
        "System.Numerics.BigIntegerCalculator::Divide",
        "System.Numerics.BigIntegerCalculator::Gcd",
        "System.Numerics.BigIntegerCalculator::Pow",
        "System.SR::GetResourceString",
        "System.HashCode::AddBytes",
        "System.HashCode::ToHashCode",
        "System.Numerics.BitOperations::LeadingZeroCount",
        "System.ArgumentOutOfRangeException::ThrowIfNegative",
        "System.ArgumentOutOfRangeException::ThrowNegative",
        "System.Buffers.Binary.BinaryPrimitives::WriteUInt32BigEndian",
        "System.Range::GetOffsetAndLength",
    ):
        require(callee_counts[required_member] >= 1, f"Expected real IL calls to {required_member}, got 0")

    return {
        "dispatch_rows": len(disp),
        "linked_roots": len(linked_20000),
        "legacy_1011b": len(legacy_1011b),
        "managed_events": sum(actions.values()),
        "numerics_events": dst_shas[num_sha],
        "corelib_events": dst_shas[core_sha],
        "unique_il_methods": len(callee_counts),
        "actions": dict(actions),
        "bigint_cctor": callee_counts["System.Numerics.BigInteger::.cctor"],
        "hashcode_cctor": callee_counts["System.HashCode::.cctor"],
    }


def build_and_run_context_exe(work: Path, caller_dll: Path, oracle_map: dict, lib: Path):
    ctx_c = HERE / "big_integer_context.c"
    ctx_obj = work / "big_integer_context.obj"
    ctx_exe = work / "big_integer_context.exe"
    subprocess.run([
        "cl", "/nologo", "/O2", "/MD", "/W4", "/WX", "/utf-8",
        f"/I{NOVA / 'docs/contracts'}", f"/Fo{ctx_obj}", f"/Fe{ctx_exe}", str(ctx_c),
        str(lib), "bcrypt.lib", "/link", "/OPT:REF", "/OPT:ICF", "/WX",
    ], cwd=work, check=True)
    cmd = [
        str(ctx_exe), str(caller_dll), str(RUNTIME_DLL), str(CORELIB_DLL), str(NUMERICS_DLL),
        str(oracle_map["ArithmeticAndNormalization"][0]),
        str(oracle_map["GcRootingAndReclamation"][0]),
        str(oracle_map["ExceptionContracts"][0]),
        str(oracle_map["MultiLimbPowDivGcd"][0]),
        str(oracle_map["ArithmeticAndNormalization"][1]),
        str(oracle_map["ArithmeticAndNormalization"][2]),
    ]
    p = subprocess.run(cmd, capture_output=True, text=True)
    require(p.returncode == 0, f"big_integer_context.exe failed (rc={p.returncode}):\n{p.stdout}{p.stderr}")
    print(" ", p.stdout.strip())


def main():
    global NUMERICS_DLL, CORELIB_DLL, RUNTIME_DLL
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--lib", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, default=Path(shutil.which("dotnet")).parent /
                        "shared/Microsoft.NETCore.App/10.0.14")
    args = parser.parse_args()
    runtime = args.runtime.resolve()
    NUMERICS_DLL = runtime / "System.Runtime.Numerics.dll"
    CORELIB_DLL = runtime / "System.Private.CoreLib.dll"
    RUNTIME_DLL = runtime / "System.Runtime.dll"
    plain = args.hosts.resolve() / "priority_plain.exe"
    audit = args.hosts.resolve() / "bcl_audit_host.exe"
    cases_cs = HERE / "BigIntegerCases.cs"
    work = args.out.resolve()
    work.mkdir(parents=True, exist_ok=False)
    # 1. Build BigIntegerCases.dll & verify .NET 10.0.14 oracle determinism (tiered=1 == tiered=0)
    caller_dll = build(work / "caller", "BigIntegerCases", cases_cs.read_text(encoding="utf-8"),
                       "<OutputType>Exe</OutputType>" + PROJECT)
    env_t1 = os.environ.copy(); env_t1["COMPlus_TieredCompilation"] = "1"
    env_t0 = os.environ.copy(); env_t0["COMPlus_TieredCompilation"] = "0"
    o1 = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", str(caller_dll)],
                        env=env_t1, capture_output=True, text=True, check=True).stdout
    o0 = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", str(caller_dll)],
                        env=env_t0, capture_output=True, text=True, check=True).stdout
    require(o1 == o0, "Oracle mismatch between TieredCompilation=1 and 0")
    tsv = work / "oracle.tsv"
    tsv.write_text(o1, encoding="utf-8")
    oracle_map = {}
    for line in o1.splitlines():
        parts = line.split("\t")
        oracle_map[parts[1]] = [int(x) for x in parts[2:]]
    require(len(oracle_map) == 9 and all(len(v) == 5 for v in oracle_map.values()), "Incomplete oracle")
    require(oracle_map["SharedHashCode"] == [1] * 5, "Inconsistent CoreLib HashCode seed")
    print(f"[1/6] Oracle verified (tiered=1 == tiered=0): {len(oracle_map)} methods, {len(oracle_map)*5} rows")

    # 2. Dual-host positive verification (forward + reverse load orders)
    fwd_deps = [RUNTIME_DLL, CORELIB_DLL, NUMERICS_DLL]
    rev_deps = [NUMERICS_DLL, CORELIB_DLL, RUNTIME_DLL]
    for label, deps in (("forward", fwd_deps), ("reverse", rev_deps)):
        loads = [a for d in deps for a in ("--load", str(d))]
        p_plain = subprocess.run([str(plain), *loads, str(caller_dll), str(tsv)],
                                 capture_output=True, text=True)
        require(p_plain.returncode == 0, f"plain {label} failed:\n{p_plain.stdout}{p_plain.stderr}")
        disp_p = work / f"{label}_disp.tsv"
        mg_p = work / f"{label}_managed.tsv"
        p_audit = subprocess.run([str(audit), *loads, str(caller_dll), str(tsv), str(disp_p), str(mg_p)],
                                 capture_output=True, text=True)
        require(p_audit.returncode == 0, f"audit {label} failed:\n{p_audit.stdout}{p_audit.stderr}")
        require(p_plain.stdout == p_audit.stdout, f"plain vs audit stdout mismatch on {label}")

    require(filecmp.cmp(work / "forward_disp.tsv", work / "reverse_disp.tsv", shallow=False),
            "forward vs reverse dispatch.tsv differed")
    require(filecmp.cmp(work / "forward_managed.tsv", work / "reverse_managed.tsv", shallow=False),
            "forward vs reverse managed.tsv differed")
    stats = audit_managed_events(caller_dll, work / "forward_disp.tsv", work / "forward_managed.tsv")
    print(f"[2/6] Dual-host forward==reverse PASS: {json.dumps(stats)}")

    # 3. Bare-load [] & 2-pack [Runtime, CoreLib] standalone controls (ArithmeticAndNormalization only)
    ctrl_tsv = work / "ctrl.tsv"
    ctrl_tsv.write_text(
        "BigIntegerCases\tArithmeticAndNormalization\t"
        + "\t".join(str(x) for x in oracle_map["ArithmeticAndNormalization"]) + "\n",
        encoding="utf-8",
    )
    for label, deps in (("bare", []), ("2pack", [RUNTIME_DLL, CORELIB_DLL])):
        loads = [a for d in deps for a in ("--load", str(d))]
        dp = work / f"ctrl_{label}_disp.tsv"
        mp = work / f"ctrl_{label}_managed.tsv"
        p = subprocess.run([str(audit), *loads, str(caller_dll), str(ctrl_tsv), str(dp), str(mp)],
                           capture_output=True, text=True)
        require(p.returncode == 0, f"control {label} failed:\n{p.stdout}{p.stderr}")
        dlines = [l.split("\t") for l in dp.read_text(encoding="utf-8").splitlines() if l.strip()]
        b1011 = [r for r in dlines if len(r) >= 3 and r[2].upper() == "1011B"]
        b20000 = [r for r in dlines if len(r) >= 3 and r[2].upper() in ("20000", "20001") and "BigInteger" in r[0]]
        require(len(b1011) > 0 and len(b20000) == 0,
                f"control {label} unexpected counts: 1011B={len(b1011)} 20000={len(b20000)}")
    print("[3/6] Bare-load & 2-pack standalone controls PASS (legacy 1011B preserved when Numerics absent)")

    # 4. Refusal & tampering matrix (8 invoke refusals, 1 invalid image, 0 legacy 1011B, 0 BigInteger IL events)
    tdir = work / "tamper"
    tdir.mkdir()
    num_copy = tdir / "System.Runtime.Numerics.copy.dll"
    core_copy = tdir / "System.Private.CoreLib.copy.dll"
    shutil.copy2(NUMERICS_DLL, num_copy)
    shutil.copy2(CORELIB_DLL, core_copy)

    num_bad_ver = tdir / "System.Runtime.Numerics.badver.dll"
    patch_assembly_version(NUMERICS_DLL, num_bad_ver, 9)
    num_bad_field = tdir / "System.Runtime.Numerics.badfield.dll"
    patch_ascii_string(NUMERICS_DLL, num_bad_field, b"\x00_sign\x00", b"\x00_sigX\x00")
    core_bad_ver = tdir / "System.Private.CoreLib.badver.dll"
    patch_assembly_version(CORELIB_DLL, core_bad_ver, 9)
    caller_bad_ver = tdir / "BigIntegerCases.badver.dll"
    patch_assemblyref_version(caller_dll, caller_bad_ver, b"System.Runtime.Numerics", 9)

    refusals = [
        ("numerics_only", caller_dll, [NUMERICS_DLL]),
        ("no_core", caller_dll, [RUNTIME_DLL, NUMERICS_DLL]),
        ("no_runtime", caller_dll, [CORELIB_DLL, NUMERICS_DLL]),
        ("dup_numerics", caller_dll, [RUNTIME_DLL, CORELIB_DLL, NUMERICS_DLL, num_copy]),
        ("dup_core", caller_dll, [RUNTIME_DLL, CORELIB_DLL, core_copy, NUMERICS_DLL]),
        ("tampered_numerics_ver", caller_dll, [RUNTIME_DLL, CORELIB_DLL, num_bad_ver]),
        ("tampered_numerics_field", caller_dll, [RUNTIME_DLL, CORELIB_DLL, num_bad_field]),
        ("tampered_core_ver", caller_dll, [RUNTIME_DLL, core_bad_ver, NUMERICS_DLL]),
        ("tampered_caller_ver", caller_bad_ver, [RUNTIME_DLL, CORELIB_DLL, NUMERICS_DLL]),
    ]
    for name, c_dll, deps in refusals:
        loads = [a for d in deps for a in ("--load", str(d))]
        dp = work / f"ref_{name}_disp.tsv"
        mp = work / f"ref_{name}_managed.tsv"
        p_pl = subprocess.run([str(plain), *loads, str(c_dll), str(ctrl_tsv)], capture_output=True, text=True)
        p_au = subprocess.run([str(audit), *loads, str(c_dll), str(ctrl_tsv), str(dp), str(mp)],
                              capture_output=True, text=True)
        require(p_pl.returncode == 1 and p_au.returncode == 1,
                f"refusal {name} unexpectedly succeeded: rc={p_pl.returncode}/{p_au.returncode}")
        for run in (p_pl, p_au):
            diagnostics = run.stdout + run.stderr
            if name == "tampered_core_ver":
                # The wrong identity invalidates CoreLib-only UnsafeAccessor metadata.
                require("load failed status=3" in diagnostics and
                        "MethodDef RVA inconsistent with method flags" in diagnostics and
                        "input=" not in diagnostics, f"Expected invalid image at load:\n{diagnostics}")
                continue
            require(re.findall(r"\bstatus=(\d+)\b", diagnostics) == ["5"] * 5,
                    f"refusal {name} expected five status=5 results:\n{diagnostics}")
        dlines = [l.split("\t") for l in dp.read_text(encoding="utf-8").splitlines() if l.strip()] if dp.exists() else []
        mlines = [l for l in mp.read_text(encoding="utf-8").splitlines() if l.strip()] if mp.exists() else []
        b1011 = [r for r in dlines if len(r) >= 3 and r[2].upper() == "1011B"]
        require(len(b1011) == 0 and len(mlines) == 0,
                f"refusal {name} leaked execution: 1011B={len(b1011)} managed={len(mlines)}")
    print(f"[4/6] Refusal & tampering matrix PASS ({len(refusals)}/{len(refusals)} refused before execution, 0 leaks)")

    # 5. C ABI v1 same-context recovery, uncaught exception rollback, batch, reverse-order, stale handle
    print("[5/6] Building & running C ABI v1 same-context recovery test...")
    build_and_run_context_exe(work, caller_dll, oracle_map, args.lib.resolve())

    # 6. Adjacent BigInteger32.cs regression (31 methods / 155 rows) in BOTH 2-pack AND 3-pack
    bi32 = (HERE.parent / "priority/BigInteger32.cs").read_text(encoding="utf-8")
    methods = re.findall(r"public static int (\w+)\(int ", bi32)
    require(len(methods) == 31, "Expected 31 BigInteger32 methods")

    driver = """
    public static class Driver
    {
        public static void Main()
        {
            int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
            (string name, System.Converter<int, int> fn)[] all = [
    """ + "\n".join(f'            ("{m}", BigInteger32Cases.{m}),' for m in methods) + """
            ];
            foreach (var (name, fn) in all)
                System.Console.WriteLine($"BigInteger32Cases\\t{name}\\t" + string.Join("\\t", System.Array.ConvertAll(xs, fn)));
        }
    }
    """

    out = work / "bi32"
    bi32_dll = build(out / "caller", "BigInt32Standalone", bi32 + "\n" + driver, "<OutputType>Exe</OutputType>" + PROJECT)
    ora = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", str(bi32_dll)],
                         capture_output=True, text=True, check=True)
    bi32_tsv = out / "oracle.tsv"
    bi32_tsv.write_text(ora.stdout, encoding="utf-8")

    for label, deps in (("2pack", [RUNTIME_DLL, CORELIB_DLL]), ("3pack", fwd_deps)):
        loads = [a for d in deps for a in ("--load", str(d))]
        p_pl = subprocess.run([str(plain), *loads, str(bi32_dll), str(bi32_tsv)], capture_output=True, text=True)
        dp = work / f"bi32_{label}_disp.tsv"
        mp = work / f"bi32_{label}_managed.tsv"
        p_au = subprocess.run([str(audit), *loads, str(bi32_dll), str(bi32_tsv), str(dp), str(mp)],
                              capture_output=True, text=True)
        require(p_pl.returncode == 0 and p_au.returncode == 0,
                f"BigInteger32 {label} failed:\n{p_au.stdout}{p_au.stderr}")
        require(p_pl.stdout == p_au.stdout, f"BigInteger32 {label} plain vs audit mismatch")
        dlines = [l.split("\t") for l in dp.read_text(encoding="utf-8").splitlines() if l.strip()]
        b20000 = [r for r in dlines if len(r) >= 3 and r[2].upper() in ("20000", "20001") and "BigInteger" in r[0]]
        if label == "3pack":
            require(len(b20000) >= 1400, f"BigInteger32 3pack expected >=1400 linked BigInteger calls, got {len(b20000)}")
        else:
            require(len(b20000) == 0, f"BigInteger32 2pack expected 0 linked BigInteger calls, got {len(b20000)}")
    print("[6/6] BigInteger32.cs regression PASS (31/31 methods, 155/155 rows in BOTH 2-pack and 3-pack, dual-host exact)")
    print("\nALL z815 BIG_INTEGER_LINKED CHECKS PASSED!")


if __name__ == "__main__":
    main()
