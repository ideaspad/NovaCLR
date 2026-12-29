"""z802 C# 14 differential matrix, C# 13 downgrade, dual-host, and mutation refusal verifier."""

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess

DOTNET = Path(shutil.which("dotnet") or "dotnet").resolve()
SDK_VER = "10.0.403"
RT_VER = "10.0.14"
CSC = DOTNET.parent / "sdk" / SDK_VER / "Roslyn/bincore/csc.dll"
REFS = DOTNET.parent / "packs/Microsoft.NETCore.App.Ref" / RT_VER / "ref/net10.0"
SHARED = DOTNET.parent / "shared/Microsoft.NETCore.App" / RT_VER

CORELIB = SHARED / "System.Private.CoreLib.dll"
SYSRT = SHARED / "System.Runtime.dll"
SYSMEM = SHARED / "System.Memory.dll"

INPUTS = [0, 1, -1, -2147483648, 2147483647]
METHODS = [
    "NullCondFieldsAndProps",
    "NullCondCompoundAndCoalesce",
    "NullCondArraysAndExceptions",
    "NullCondIndexerAndEvents",
    "PartialCtorHierarchyAndStruct",
    "PartialEventsInstanceAndStatic",
    "PartialEventsByRefAndException",
    "LambdaModifiersIntAndNarrow",
    "LambdaModifiersWideAndFloat",
    "LambdaModifiersStructAndRef",
    "LambdaModifiersSpanMulticastAndThrow",
    "UnboundNameofAll",
    "ParamsSpanIntFull",
    "ParamsSpanPrimitivesRuntime",
    "ParamsSpanPrimitivesConst",
    "ParamsSpanRefsAndGC",
    "ParamsSpanWritableAndGeneric",
]

DOWNGRADE_PROBES = {
    "NullCondAssign": (
        "14", "13", {"CS9260"},
        "public sealed class C { public int X; public static void F(C? c) { c?.X = 1; } }\n"
    ),
    "PartialCtor": (
        "14", "13", {"CS1073", "CS9260"},
        "public partial class C { public partial C(int x); }\n"
        "public partial class C { public int X; public partial C(int x) => X = x; }\n"
    ),
    "PartialEvent": (
        "14", "13", {"CS8703", "CS9260"},
        "using System;\n"
        "public partial class C { public partial event Action? E; }\n"
        "public partial class C { private Action? _e; public partial event Action? E { add => _e += value; remove => _e -= value; } }\n"
    ),
    "LambdaModifiers": (
        "14", "13", {"CS9260"},
        "public delegate void D(ref int x, in int y, out int z);\n"
        "public static class C { public static D F() => (ref a, in b, out c) => { c = a; a += b; }; }\n"
    ),
    "UnboundNameof": (
        "14", "13", {"CS9260"},
        "using System.Collections.Generic;\n"
        "public static class C { public static string F() => nameof(List<>); }\n"
    ),
    "ParamsReadOnlySpan": (
        "13", "12", {"CS9202", "CS0225", "CS9260", "CS8936"},
        "using System;\n"
        "public static class C { public static int F(params ReadOnlySpan<int> xs) => xs.Length; }\n"
    ),
}


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run_cmd(cmd, check=True):
    p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")
    if check and p.returncode != 0:
        raise RuntimeError(f"Command failed rc={p.returncode}: {cmd}\n{p.stdout}")
    return p


def compile_cs(src: Path, out_dll: Path, langversion: str, optimize: bool):
    args = [
        str(DOTNET), str(CSC), "-nologo", "-noconfig", "-nostdlib",
        "-target:library", f"-langversion:{langversion}", "-nullable:enable",
        "-optimize+" if optimize else "-optimize-",
        f"-out:{out_dll}",
        f"-r:{REFS / 'System.Runtime.dll'}",
        f"-r:{REFS / 'System.Collections.dll'}",
        f"-r:{REFS / 'System.Memory.dll'}",
        str(src),
    ]
    if not optimize:
        args.insert(-1, "-debug:portable")
    return run_cmd(args, check=True)


def run_oracle(dll: Path, type_name: str, methods: list[str], work: Path, out_tsv: Path):
    driver_cs = work / f"Oracle_{type_name}_{dll.stem}.cs"
    calls = "\n".join(
        f'        Console.Write("{type_name}\\t{m}");\n'
        f'        foreach (int x in inputs) Console.Write("\\t" + {type_name}.{m}(x));\n'
        f'        Console.WriteLine();'
        for m in methods
    )
    driver_cs.write_text(
        "using System;\n"
        "static class Oracle {\n"
        "    static void Main() {\n"
        "        int[] inputs = { 0, 1, -1, int.MinValue, int.MaxValue };\n"
        f"{calls}\n"
        "    }\n"
        "}\n",
        encoding="utf-8",
    )
    driver_dll = work / f"Oracle_{type_name}_{dll.stem}.dll"
    run_cmd([
        str(DOTNET), str(CSC), "-nologo", "-noconfig", "-nostdlib",
        "-target:exe", "-langversion:14", "-optimize+",
        f"-out:{driver_dll}",
        f"-r:{REFS / 'System.Runtime.dll'}",
        f"-r:{REFS / 'System.Console.dll'}",
        f"-r:{dll}",
        str(driver_cs),
    ])
    rcfg = work / f"Oracle_{type_name}_{dll.stem}.runtimeconfig.json"
    rcfg.write_text(json.dumps({
        "runtimeOptions": {
            "tfm": "net10.0",
            "rollForward": "Disable",
            "framework": {"name": "Microsoft.NETCore.App", "version": RT_VER},
        }
    }), encoding="utf-8")
    res = run_cmd([str(DOTNET), str(driver_dll)])
    lines = [ln.strip() for ln in res.stdout.splitlines() if ln.strip()]
    if len(lines) != len(methods):
        raise RuntimeError(f"Expected {len(methods)} oracle lines, got {len(lines)}")
    out_tsv.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return lines


def make_mutations(good_dll: Path, out_dir: Path) -> list[Path]:
    raw = bytearray(good_dll.read_bytes())

    # 1. Tamper <PrivateImplementationDetails>::InlineArrayElementRef IL (13 bytes: 02 28 .. .. 2B 03 28 .. .. 2B 2A)
    # Find 13-byte body starting with 0x02 0x28 .. .. 0x2B 0x03 0x28 .. .. 0x2B 0x2A preceded by tiny header (0x36 = (13<<2)|2)
    m1 = bytearray(raw)
    found1 = 0
    for i in range(len(m1) - 14):
        if m1[i] == ((13 << 2) | 2) and m1[i+1] == 0x02 and m1[i+2] == 0x28 and m1[i+6] == 0x2B and m1[i+7] == 0x03 and m1[i+8] == 0x28 and m1[i+12] == 0x2B and m1[i+13] == 0x2A:
            # Mutate ldarg.1 (0x03) -> ldarg.0 (0x02) inside InlineArrayElementRef/InlineArrayAsSpan
            m1[i+7] = 0x02
            found1 += 1
    if found1 < 1:
        raise RuntimeError("Could not locate 13-byte InlineArray helper IL to tamper")
    p1 = out_dir / "mut1_inline_elemref.dll"
    p1.write_bytes(m1)

    # 2. Tamper <PrivateImplementationDetails>::InlineArrayAsReadOnlySpan IL (18 bytes: tiny header (18<<2)|2 = 0x4A)
    m2 = bytearray(raw)
    found2 = 0
    for i in range(len(m2) - 19):
        if m2[i] == ((18 << 2) | 2) and m2[i+1] == 0x02 and m2[i+2] == 0x28 and m2[i+6] == 0x2B and m2[i+7] == 0x28 and m2[i+11] == 0x2B and m2[i+12] == 0x03 and m2[i+18] == 0x2A:
            m2[i+12] = 0x16  # ldarg.1 -> ldc.i4.0
            found2 += 1
    if found2 < 1:
        raise RuntimeError("Could not locate 18-byte InlineArrayAsReadOnlySpan IL to tamper")
    p2 = out_dir / "mut2_inline_asrospan.dll"
    p2.write_bytes(m2)

    # 3. Tamper writable ldelema System.String (0x8F <System.String TypeRef>) -> wrong TypeRef (0x01000001)
    # Find 0x8F followed by 0x.. 0x00 0x00 0x01 and preceded by non-0x1E (non-readonly) and followed by stloc/ldind.ref
    m3 = bytearray(raw)
    found3 = 0
    for i in range(2, len(m3) - 6):
        if m3[i] == 0x8F and m3[i+4] == 0x01 and m3[i+3] == 0x00 and m3[i+2] == 0x00 and m3[i-1] != 0x1E:
            # Check if next instruction is stloc.s (0x13) or stloc.0..3 (0x0a..0x0d)
            if m3[i+5] in (0x0A, 0x0B, 0x0C, 0x0D, 0x13):
                m3[i+1] = 0x01  # TypeRef row 1 (CompilationRelaxationsAttribute, not String!)
                found3 += 1
    if found3 < 1:
        raise RuntimeError("Could not locate writable ldelema System.String to tamper")
    p3 = out_dir / "mut3_string_ldelema.dll"
    p3.write_bytes(m3)

    # 4. Tamper delegate direction mismatch: compile a small valid C# 14 DLL with ModString(in string, ref string, out string)
    # and flip Param.Flags on Invoke's param 1 from In (0x0001) to Out (0x0002) -> breaks Invoke/body direction parity!
    # Even cleaner: flip an ldind.ref (0x50) -> stind.ref (0x51) or flip IsReadOnlyAttribute? No, compile a dedicated
    # mutated copy where ModString's lambda body tries to stind.ref (0x51) onto an `in string` parameter!
    # Wait: in CSharp14Matrix.dll, ModString lambda is:
    #   ldarg.2; ldarg.2; ldind.ref; ldarg.1; ldind.ref; call Concat; stind.ref ...
    # Replace ldarg.2 (0x04) at the start of ModString lambda with ldarg.1 (0x03) -> writes through `in string`!
    m4 = bytearray(raw)
    # Pattern of ModString lambda: 04 04 50 03 50 28 .. .. .. 0A 51 05 04 50 02 7B
    found4 = 0
    for i in range(len(m4) - 16):
        if m4[i] == 0x04 and m4[i+1] == 0x04 and m4[i+2] == 0x50 and m4[i+3] == 0x03 and m4[i+4] == 0x50 and m4[i+5] == 0x28 and m4[i+10] == 0x51:
            m4[i] = 0x03  # write to `in string src` instead of `ref string acc`!
            found4 += 1
    if found4 < 1:
        raise RuntimeError("Could not locate ModString lambda IL to tamper")
    p4 = out_dir / "mut4_readonly_string_write.dll"
    p4.write_bytes(m4)

    return [p1, p2, p3, p4]


def check_trace(lines):
    counts = Counter()
    core_hash = sha256(CORELIB)
    for line in lines:
        fields = line.split("\t")
        if len(fields) != 9 or fields[5] != core_hash:
            raise ValueError(f"Unexpected CoreLib event: {line}")
        counts[fields[-1]] += 1
    if not counts["enter"] or counts["enter"] != counts["return"] + counts["unwind"]:
        raise ValueError(f"Unbalanced CoreLib trace: {counts}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True, help="Directory containing all three hosts and cs14_z802_recovery.exe")
    parser.add_argument("--work", type=Path, required=True, help="New output directory")
    parser.add_argument("--baseline", type=Path, help="Optional NY19 priority_plain.exe for pre-fix reproduction")
    args = parser.parse_args()
    work = args.work.resolve()
    work.mkdir(parents=True)
    bin_dir = args.bin.resolve()
    matrix_cs = Path(__file__).resolve().with_name("CSharp14Matrix.cs")
    struct_cs = matrix_cs.with_name("CSharp14StructAssign.cs")

    rel_dll = work / "CSharp14Matrix_rel.dll"
    dbg_dll = work / "CSharp14Matrix_dbg.dll"
    srel_dll = work / "CSharp14StructAssign_rel.dll"
    sdbg_dll = work / "CSharp14StructAssign_dbg.dll"

    print("=== 1. Compiling C# 14 Matrix (Release & Debug) with SDK", SDK_VER, "===")
    compile_cs(matrix_cs, rel_dll, "14", True)
    compile_cs(matrix_cs, dbg_dll, "14", False)
    compile_cs(struct_cs, srel_dll, "14", True)
    compile_cs(struct_cs, sdbg_dll, "14", False)
    print(f"  CSharp14Matrix_rel.dll sha256={sha256(rel_dll)}")
    print(f"  CSharp14Matrix_dbg.dll sha256={sha256(dbg_dll)}")
    print(f"  CSharp14StructAssign_rel.dll sha256={sha256(srel_dll)}")
    print(f"  CSharp14StructAssign_dbg.dll sha256={sha256(sdbg_dll)}")

    print("=== 2. Generating .NET 10.0.14 Oracle (Release & Debug parity) ===")
    m_tsv = work / "matrix_cases.tsv"
    m_dbg_tsv = work / "matrix_cases_dbg.tsv"
    s_tsv = work / "struct_cases.tsv"
    s_dbg_tsv = work / "struct_cases_dbg.tsv"
    l_rel = run_oracle(rel_dll, "CSharp14Matrix", METHODS, work, m_tsv)
    l_dbg = run_oracle(dbg_dll, "CSharp14Matrix", METHODS, work, m_dbg_tsv)
    if l_rel != l_dbg:
        raise RuntimeError("Release vs Debug .NET oracle mismatch on CSharp14Matrix")
    sl_rel = run_oracle(srel_dll, "CSharp14StructAssign", ["NullCondStructField"], work, s_tsv)
    sl_dbg = run_oracle(sdbg_dll, "CSharp14StructAssign", ["NullCondStructField"], work, s_dbg_tsv)
    if sl_rel != sl_dbg:
        raise RuntimeError("Release vs Debug .NET oracle mismatch on CSharp14StructAssign")
    print(f"  Oracle PASS: {len(METHODS)+1} methods / {(len(l_rel)+len(sl_rel))*len(INPUTS)} rows (Release == Debug)")

    if args.baseline:
        print("=== 3. Baseline frozenNY19 pre-fix reproduction ===")
        base_res = run_cmd([
            str(args.baseline.resolve()),
            "--load", str(CORELIB), "--load", str(SYSRT), "--load", str(SYSMEM),
            str(rel_dll), str(m_tsv),
        ], check=False)
        (work / "baseline_frozenNY19.log").write_text(base_res.stdout, encoding="utf-8")
        base_pass = len(re.findall(r"^PASS ", base_res.stdout, re.M))
        base_fail_rows = len(re.findall(r"status=[1-9]", base_res.stdout))
        print(f"  frozenNY19 baseline: rc={base_res.returncode} pass_methods={base_pass}/{len(METHODS)} fail_rows={base_fail_rows}/{len(METHODS)*5}")
        if (base_res.returncode, base_pass, base_fail_rows) != (1, 8, 45):
            raise RuntimeError("NY19 failure not reproduced")

    print("=== 4. z802 Dual-Host Execution (priority_plain, bcl_audit_host, compat_priority) ===")
    for host in ("priority_plain.exe", "bcl_audit_host.exe", "compat_priority.exe"):
        for label, dll, tsv in (
            ("Matrix_Release", rel_dll, m_tsv),
            ("Matrix_Debug", dbg_dll, m_tsv),
            ("Struct_Release", srel_dll, s_tsv),
            ("Struct_Debug", sdbg_dll, s_tsv),
        ):
            if host == "compat_priority.exe" and "Debug" in label:
                continue
            pre = ["--trace-images"] if host == "compat_priority.exe" else []
            post = []
            if host == "bcl_audit_host.exe":
                post = [str(work / f"raw_{label}.tsv"), str(work / f"audit_{label}.tsv")]
            elif host == "compat_priority.exe":
                post = [str(work / f"trace_{label}.tsv")]
            res = run_cmd([
                str(bin_dir / host),
                *pre,
                "--load", str(CORELIB), "--load", str(SYSRT), "--load", str(SYSMEM),
                str(dll), str(tsv),
                *post,
            ], check=True)
            passes = len(re.findall(r"^PASS ", res.stdout, re.M))
            expected_m = len(METHODS) if "Matrix" in label else 1
            if passes != expected_m:
                raise RuntimeError(f"{host} {label}: expected {expected_m} PASS lines, got {passes}\n{res.stdout}")
            audit_note = ""
            if host == "bcl_audit_host.exe":
                audit_lines = (work / f"audit_{label}.tsv").read_text(encoding="utf-8").splitlines()
                if "Matrix" in label:
                    check_trace(audit_lines)
                audit_note = f" audit_events={len(audit_lines)}"
            print(f"  PASS {host:<20} {label:<15} methods={passes}/{expected_m} rows={passes*5}/{expected_m*5}{audit_note}")

    print("=== 5. Isolated C# 13 / C# 12 Compilation-Failure Downgrade Checks ===")
    for name, (ok_ver, bad_ver, expected_codes, code) in DOWNGRADE_PROBES.items():
        cs = work / f"dg_{name}.cs"
        cs.write_text(code, encoding="utf-8")
        compile_cs(cs, work / f"dg_{name}_ok.dll", ok_ver, True)
        bad_p = run_cmd([
            str(DOTNET), str(CSC), "-nologo", "-noconfig", "-nostdlib",
            "-target:library", f"-langversion:{bad_ver}", "-nullable:enable",
            f"-out:{work / f'dg_{name}_bad.dll'}",
            f"-r:{REFS / 'System.Runtime.dll'}",
            f"-r:{REFS / 'System.Collections.dll'}",
            f"-r:{REFS / 'System.Memory.dll'}",
            str(cs),
        ], check=False)
        if bad_p.returncode == 0:
            raise RuntimeError(f"Downgrade probe {name} unexpectedly compiled under C# {bad_ver}")
        codes = set(re.findall(r"error (CS\d+):", bad_p.stdout))
        if not (codes & expected_codes):
            raise RuntimeError(f"Downgrade probe {name} C# {bad_ver} codes={codes} did not intersect {expected_codes}\n{bad_p.stdout}")
        print(f"  DOWNGRADE_OK {name:<20} C#{ok_ver}=PASS C#{bad_ver}=REJECT codes={sorted(codes)}")

    print("=== 6. Mutated-IL Refusal & Same-Context C ABI v1 Recovery ===")
    muts = make_mutations(rel_dll, work)
    rec_exe = bin_dir / "cs14_z802_recovery.exe"
    r = run_cmd([
        str(rec_exe),
        str(CORELIB), str(SYSRT), str(SYSMEM),
        str(rel_dll), str(m_tsv),
        *(str(m) for m in muts),
    ], check=True)
    if "CS14_Z802_RECOVERY_PASS" not in r.stdout:
        raise RuntimeError(f"Missing recovery marker: {r.stdout}")
    print(r.stdout.strip())

    print("=== ALL Z802 MATRIX VERIFICATIONS PASSED ===")


if __name__ == "__main__":
    main()
