"""TASK-050 C# 14 verification suite (positive, refusal, recovery, dual-host + CoreLib IL audit)."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parent
SDK_CSC = Path(r"C:\Program Files\dotnet\sdk\10.0.403\Roslyn\bincore\csc.dll")
REFS_DIR = Path(r"C:\Program Files\dotnet\packs\Microsoft.NETCore.App.Ref\10.0.14\ref\net10.0")
RUNTIME_DIR = Path(r"C:\Program Files\dotnet\shared\Microsoft.NETCore.App\10.0.14")
CORELIB = RUNTIME_DIR / "System.Private.CoreLib.dll"
SYSRUNTIME = RUNTIME_DIR / "System.Runtime.dll"
SYSMEMORY = RUNTIME_DIR / "System.Memory.dll"

EXPECTED_METHODS = [
    "SpreadBoolArray",
    "SpreadStringArray",
    "SpreadObjectArray",
    "SpreadCharFromString",
    "SpreadCharFromStringUnwind",
    "SpreadNumericAll",
    "SpreadSpanEdges",
    "FieldPlainAndVirtual",
    "FieldStruct",
    "FieldGenericClassInt",
    "FieldGenericClassString",
    "FieldGenericClassArray",
    "FieldGenericStruct",
    "FieldGenericNullRef",
    "ExtGenericSpreadPrimitives",
    "ExtGenericSpreadReferences",
    "ExtGenericFieldBox",
    "ExtStringAndRefStruct",
]

STANDALONE_METHODS = [
    "SpreadStringArray",
    "SpreadObjectArray",
    "SpreadCharFromString",
    "SpreadCharFromStringUnwind",
    "SpreadSpanEdges",
    "FieldPlainAndVirtual",
    "FieldStruct",
    "FieldGenericClassInt",
    "FieldGenericClassString",
    "FieldGenericClassArray",
    "FieldGenericStruct",
    "FieldGenericNullRef",
    "ExtGenericSpreadReferences",
    "ExtGenericFieldBox",
    "ExtStringAndRefStruct",
]


def run_cmd(cmd, cwd=None, check=True, timeout=180):
    res = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=timeout)
    if check and res.returncode != 0:
        raise RuntimeError(f"Command failed ({res.returncode}): {cmd}\nSTDOUT:\n{res.stdout}\nSTDERR:\n{res.stderr}")
    return res


def compile_cs14(work: Path, optimize: bool) -> tuple[Path, dict[str, list[int]], Path]:
    label = "release" if optimize else "debug"
    out_dir = work / label
    out_dir.mkdir(parents=True, exist_ok=True)
    dll = out_dir / "Cs14Cases.dll"
    refs = [f"-r:{p}" for p in sorted(REFS_DIR.glob("*.dll"))]
    cmd = [
        "dotnet", str(SDK_CSC),
        "-nologo", "-nostdlib+", "-noconfig", "-warnaserror+", "-deterministic+",
        "-langversion:14",
        "-optimize+" if optimize else "-optimize-",
        "-target:exe",
        f"-out:{dll}",
        *refs,
        str(ROOT / "Cs14Cases.cs"),
    ]
    run_cmd(cmd, cwd=out_dir)

    cfg = {
        "runtimeOptions": {
            "tfm": "net10.0",
            "rollForward": "Disable",
            "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"},
        }
    }
    (out_dir / "Cs14Cases.runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    oracle = run_cmd(["dotnet", "--fx-version", "10.0.14", str(dll)], cwd=out_dir)
    tsv_path = out_dir / "cases.tsv"
    tsv_path.write_text(oracle.stdout, encoding="ascii")

    rows = [line.split("\t") for line in oracle.stdout.splitlines() if line.strip()]
    got_names = [r[1] for r in rows]
    if got_names != EXPECTED_METHODS:
        raise RuntimeError(f"[{label}] oracle methods mismatch: {got_names}")
    table = {r[1]: [int(x) for x in r[2:]] for r in rows}

    # Also write standalone subset TSV (methods that don't require CoreLib LinkedSpanTransfer).
    standalone_tsv = out_dir / "standalone.tsv"
    standalone_lines = [line for line in oracle.stdout.splitlines() if line.split("\t")[1] in STANDALONE_METHODS]
    standalone_tsv.write_text("\n".join(standalone_lines) + "\n", encoding="ascii")
    return dll, table, tsv_path


def check_cs13_refusal(work: Path):
    """Confirm C# 13 refuses field-backed properties and extension blocks."""
    cs13_dir = work / "cs13_check"
    cs13_dir.mkdir(parents=True, exist_ok=True)
    refs = [f"-r:{p}" for p in sorted(REFS_DIR.glob("*.dll"))]
    field_src = cs13_dir / "FieldOnly.cs"
    field_src.write_text("public class F { public int X { get => field; set => field = value; } }\n", encoding="ascii")
    res_field = run_cmd([
        "dotnet", str(SDK_CSC),
        "-nologo", "-nostdlib+", "-noconfig", "-langversion:13", "-target:library",
        f"-out:{cs13_dir / 'FieldOnly.dll'}", *refs, str(field_src),
    ], cwd=cs13_dir, check=False)
    if res_field.returncode == 0 or "error CS" not in (res_field.stdout + res_field.stderr):
        raise RuntimeError(f"Expected -langversion:13 to refuse field property:\n{res_field.stdout}\n{res_field.stderr}")
    res = run_cmd([
        "dotnet", str(SDK_CSC),
        "-nologo", "-nostdlib+", "-noconfig", "-langversion:13", "-target:exe",
        f"-out:{cs13_dir / 'Cs13Fail.dll'}",
        *refs,
        str(ROOT / "Cs14Cases.cs"),
    ], cwd=cs13_dir, check=False)
    if res.returncode == 0 or "error CS" not in (res.stdout + res.stderr):
        raise RuntimeError(f"Expected -langversion:13 to refuse Cs14Cases.cs:\n{res.stdout}\n{res.stderr}")
    print("PASS cs13_downgrade_refusal (confirmed C# 13 rejects both field keyword and extension blocks)")


def build_mutations(work: Path, dll: Path) -> tuple[Path, Path, Path]:
    mut_dir = work / "mutations"
    mut_dir.mkdir(parents=True, exist_ok=True)
    inspector = mut_dir / "SiteInspector.dll"
    refs = [f"-r:{p}" for p in sorted(REFS_DIR.glob("*.dll"))]
    run_cmd([
        "dotnet", str(SDK_CSC),
        "-nologo", "-nostdlib+", "-noconfig", "-langversion:14", "-optimize+",
        "-target:exe", f"-out:{inspector}",
        *refs, str(ROOT / "SiteInspector.cs"),
    ], cwd=mut_dir)
    cfg = {
        "runtimeOptions": {
            "tfm": "net10.0",
            "rollForward": "Disable",
            "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"},
        }
    }
    (mut_dir / "SiteInspector.runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    out = run_cmd(["dotnet", "--fx-version", "10.0.14", str(inspector), str(dll)], cwd=mut_dir).stdout

    methods = {}
    mrefs = []
    for line in out.splitlines():
        parts = line.split("\t")
        if parts[0] == "METHOD":
            methods[parts[1]] = (int(parts[2], 16), int(parts[3], 16), int(parts[4], 16), bytes.fromhex(parts[5]))
        elif parts[0] == "MREF":
            mrefs.append((int(parts[1], 16), parts[2], parts[3], parts[4]))

    raw = dll.read_bytes()

    def replace_unique(data: bytes, old: bytes, new: bytes, label: str) -> bytes:
        assert len(old) == len(new) and old != new
        cnt = data.count(old)
        if cnt != 1:
            raise RuntimeError(f"[{label}] expected 1 occurrence, found {cnt}")
        idx = data.index(old)
        return data[:idx] + new + data[idx + len(old):]

    # 1. bad_receiver.dll: in FieldGenericClassInt, replace newobj GenericFieldBox<int>::.ctor() with GenericFieldBox<string>::.ctor()
    int_body = methods["Cs14Cases::FieldGenericClassInt"][3]
    str_body = methods["Cs14Cases::FieldGenericClassString"][3]
    # Find 0x73 (newobj) tokens in both bodies
    def first_newobj_tok(il: bytes) -> bytes:
        for i in range(len(il) - 4):
            if il[i] == 0x73 and il[i + 4] == 0x0A:
                return il[i + 1:i + 5]
        raise RuntimeError("missing newobj 0x0A token")

    int_ctor = first_newobj_tok(int_body)
    str_ctor = first_newobj_tok(str_body)
    mut_body = int_body.replace(b"\x73" + int_ctor, b"\x73" + str_ctor, 1)
    bad_recv = mut_dir / "bad_receiver.dll"
    bad_recv.write_bytes(replace_unique(raw, int_body, mut_body, "bad_receiver"))

    # 2. bad_private.dll: change GenericFieldBox`1::set_Item MethodDef flags from Public (x6) to Private (x1)
    _, flags, rva, _ = methods["GenericFieldBox`1::set_Item"]
    assert (flags & 7) == 6
    # In MethodDef row: RVA (4 bytes LE), ImplFlags (2 bytes LE, 0x0000), Flags (2 bytes LE)
    old_row_prefix = rva.to_bytes(4, "little") + (0).to_bytes(2, "little") + flags.to_bytes(2, "little")
    new_flags = (flags & ~7) | 1
    new_row_prefix = rva.to_bytes(4, "little") + (0).to_bytes(2, "little") + new_flags.to_bytes(2, "little")
    bad_priv = mut_dir / "bad_private.dll"
    bad_priv.write_bytes(replace_unique(raw, old_row_prefix, new_row_prefix, "bad_private"))

    # 3. bad_ro_write.dll: in SpreadStringArray, replace Span<string>::get_Item token with ReadOnlySpan<string>::get_Item token
    span_get_item = [t for t, p, n, s in mrefs if n == "get_Item" and p.startswith("TS:1511") and p.endswith("010E") and "1F" not in s]
    ro_get_item = [t for t, p, n, s in mrefs if n == "get_Item" and p.startswith("TS:1511") and p.endswith("010E") and "1F" in s]
    if len(span_get_item) != 1 or len(ro_get_item) != 1:
        raise RuntimeError(f"unexpected get_Item mrefs: span={span_get_item} ro={ro_get_item}")
    sp_body = methods["Cs14Cases::SpreadStringArray"][3]
    old_call = b"\x28" + span_get_item[0].to_bytes(4, "little")
    new_call = b"\x28" + ro_get_item[0].to_bytes(4, "little")
    mut_sp = sp_body.replace(old_call, new_call, 1)
    bad_ro = mut_dir / "bad_ro_write.dll"
    bad_ro.write_bytes(replace_unique(raw, sp_body, mut_sp, "bad_ro_write"))

    return bad_recv, bad_priv, bad_ro


def verify_dual_host(bin_dir: Path, work: Path, dll: Path, tsv: Path, label: str):
    plain = bin_dir / "priority_plain.exe"
    audit = bin_dir / "bcl_audit_host.exe"
    standalone_tsv = dll.parent / "standalone.tsv"

    # 1. priority_plain WITH CoreLib + System.Runtime + System.Memory
    plain_res = run_cmd([
        str(plain),
        "--load", str(CORELIB),
        "--load", str(SYSRUNTIME),
        "--load", str(SYSMEMORY),
        str(dll), str(tsv),
    ], cwd=work)
    if f"methods={len(EXPECTED_METHODS)} rows={len(EXPECTED_METHODS) * 5} exceptions=0" not in plain_res.stdout:
        raise RuntimeError(f"[{label}] priority_plain unexpected output:\n{plain_res.stdout}")
    print(f"PASS [{label}] priority_plain (with CoreLib): methods={len(EXPECTED_METHODS)} rows={len(EXPECTED_METHODS)*5} exceptions=0")

    # 2. priority_plain standalone (without CoreLib) for standalone subset
    stand_res = run_cmd([str(plain), str(dll), str(standalone_tsv)], cwd=work)
    if f"methods={len(STANDALONE_METHODS)} rows={len(STANDALONE_METHODS) * 5} exceptions=0" not in stand_res.stdout:
        raise RuntimeError(f"[{label}] priority_plain standalone unexpected output:\n{stand_res.stdout}")
    print(f"PASS [{label}] priority_plain (standalone): methods={len(STANDALONE_METHODS)} rows={len(STANDALONE_METHODS)*5} exceptions=0")

    # 3. bcl_audit_host WITH CoreLib + trace + managed.tsv audit
    trace_tsv = work / f"{label}_audit_trace.tsv"
    managed_tsv = work / f"{label}_audit_managed.tsv"
    audit_res = run_cmd([
        str(audit),
        "--load", str(CORELIB),
        "--load", str(SYSRUNTIME),
        "--load", str(SYSMEMORY),
        str(dll), str(tsv), str(trace_tsv), str(managed_tsv),
    ], cwd=work)
    if f"methods={len(EXPECTED_METHODS)} rows={len(EXPECTED_METHODS) * 5} exceptions=0" not in audit_res.stdout:
        raise RuntimeError(f"[{label}] bcl_audit_host unexpected output:\n{audit_res.stdout}")

    # Verify CoreLib IL execution evidence in managed.tsv!
    core_sha = hashlib.sha256(CORELIB.read_bytes()).hexdigest()
    core_events = set()
    with managed_tsv.open(encoding="utf-8", newline="") as f:
        for row in csv.reader(f, delimiter="\t"):
            if len(row) >= 9 and row[5] == core_sha and row[8] == "return":
                core_events.add((row[0], row[7]))
    required_corelib = [
        ("Cs14Cases::SpreadBoolArray", "System.Array::Empty"),
        ("Cs14Cases::SpreadBoolArray", "System.ReadOnlySpan`1::CopyTo"),
        ("Cs14Cases::SpreadBoolArray", "System.Span`1::Slice"),
        ("Cs14Cases::SpreadBoolArray", "System.ReadOnlySpan`1::get_Length"),
        ("Cs14Cases::ExtGenericSpreadPrimitives", "System.ReadOnlySpan`1::CopyTo"),
        ("Cs14Cases::ExtGenericSpreadPrimitives", "System.Span`1::Slice"),
    ]
    missing = [item for item in required_corelib if item not in core_events]
    if missing:
        raise RuntimeError(f"[{label}] missing CoreLib IL events in managed.tsv: {missing}\nFound: {sorted(core_events)}")
    print(f"PASS [{label}] bcl_audit_host (dual-host + CoreLib IL audit: {len(core_events)} distinct CoreLib return edges verified)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=ROOT / "tmp" / "bin")
    parser.add_argument("--work", type=Path, default=ROOT / "tmp" / "cs14_run")
    args = parser.parse_args()

    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    check_cs13_refusal(work)

    rel_dll, rel_table, rel_tsv = compile_cs14(work, optimize=True)
    dbg_dll, dbg_table, dbg_tsv = compile_cs14(work, optimize=False)
    if rel_table != dbg_table:
        raise RuntimeError("Debug vs Release oracle mismatch!")

    verify_dual_host(args.bin.resolve(), work, rel_dll, rel_tsv, "release")
    verify_dual_host(args.bin.resolve(), work, dbg_dll, dbg_tsv, "debug")

    bad_recv, bad_priv, bad_ro = build_mutations(work, rel_dll)
    recovery_exe = args.bin.resolve() / "cs14_recovery.exe"
    if not recovery_exe.exists():
        raise RuntimeError(f"missing {recovery_exe}")
    rec_args = [
        str(recovery_exe),
        str(rel_dll), str(CORELIB), str(SYSRUNTIME),
        str(bad_recv), str(bad_priv), str(bad_ro),
        *[str(v) for v in rel_table["SpreadBoolArray"]],
        *[str(v) for v in rel_table["SpreadStringArray"]],
        *[str(v) for v in rel_table["FieldGenericClassInt"]],
        *[str(v) for v in rel_table["ExtGenericSpreadPrimitives"]],
        *[str(v) for v in rel_table["ExtGenericSpreadReferences"]],
    ]
    rec_res = run_cmd(rec_args, cwd=work)
    print(rec_res.stdout.strip())
    print("ALL C# 14 CHECKS PASSED!")


if __name__ == "__main__":
    main()
